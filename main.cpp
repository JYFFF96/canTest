#include <QApplication>
#include <QByteArray>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLibrary>
#include <QMainWindow>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QStringList>
#include <QPushButton>
#include <QSpinBox>
#include <QStatusBar>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#ifdef Q_OS_WIN
// ControlCAN.h / VCI_CAN_OBJ and VCI_INIT_CONFIG: vendor's 32-bit aligned ABI.
struct VciCanObj {
    quint32 id;
    quint32 timeStamp;
    quint8 timeFlag;
    quint8 sendType;
    quint8 remoteFlag;
    quint8 externFlag;
    quint8 dataLen;
    quint8 data[8];
    quint8 reserved[3];
};
struct VciInitConfig {
    quint32 accCode;
    quint32 accMask;
    quint32 reserved;
    quint8 filter;
    quint8 timing0;
    quint8 timing1;
    quint8 mode;
};
static_assert(sizeof(VciCanObj) == 24, "VCI_CAN_OBJ layout mismatch");
static_assert(sizeof(VciInitConfig) == 16, "VCI_INIT_CONFIG layout mismatch");

using OpenDeviceFn  = quint32 (__stdcall *)(quint32, quint32, quint32);
using CloseDeviceFn = quint32 (__stdcall *)(quint32, quint32);
using InitCanFn     = quint32 (__stdcall *)(quint32, quint32, quint32, VciInitConfig *);
using StartCanFn    = quint32 (__stdcall *)(quint32, quint32, quint32);
using ReceiveFn     = quint32 (__stdcall *)(quint32, quint32, quint32, VciCanObj *, quint32, int);
#endif

class CanTestWindow final : public QMainWindow {
public:
    CanTestWindow() {
        setWindowTitle(QStringLiteral("USBCAN-II 原始报文接收测试"));
        resize(1040, 650);

        auto *central = new QWidget(this);
        auto *layout = new QVBoxLayout(central);
        auto *tools = new QGridLayout;

        device_ = new QComboBox;
        for (int i = 0; i <= 2; ++i)
            device_->addItem(QString::number(i), i);

        channel_ = new QComboBox;
        channel_->addItem(QStringLiteral("CAN 1"), 0);
        channel_->addItem(QStringLiteral("CAN 2"), 1);

        baud_ = new QComboBox;
        baud_->addItem(QStringLiteral("250 kbps"), 250);
        baud_->addItem(QStringLiteral("500 kbps"), 500);

        connectBtn_ = new QPushButton(QStringLiteral("连接设备"));
        clearBtn_ = new QPushButton(QStringLiteral("清空数据"));
        countLabel_ = new QLabel(QStringLiteral("已接收：0 帧"));
        statusLabel_ = new QLabel(QStringLiteral("● 未连接"));

        tools->addWidget(new QLabel(QStringLiteral("设备编号")), 0, 0);
        tools->addWidget(device_, 0, 1);
        tools->addWidget(new QLabel(QStringLiteral("CAN 通道")), 0, 2);
        tools->addWidget(channel_, 0, 3);
        tools->addWidget(new QLabel(QStringLiteral("波特率")), 0, 4);
        tools->addWidget(baud_, 0, 5);
        tools->addWidget(connectBtn_, 0, 6);
        tools->addWidget(clearBtn_, 0, 7);
        tools->addWidget(statusLabel_, 1, 0, 1, 3);
        tools->addWidget(countLabel_, 1, 4, 1, 4);
        layout->addLayout(tools);

        log_ = new QPlainTextEdit;
        log_->setReadOnly(true);
        log_->setLineWrapMode(QPlainTextEdit::NoWrap);
        log_->document()->setMaximumBlockCount(5000); // prevent unlimited GUI memory
        log_->setPlaceholderText(QStringLiteral("连接成功并收到 CAN 报文后，显示 时间 / 帧 ID / DLC / DATA ..."));
        layout->addWidget(log_);

        setCentralWidget(central);
        statusBar()->showMessage(QStringLiteral("USBCAN-II (VCI 设备类型 4)：仅接收，不发送"));
        poll_.setInterval(20);
        connect(&poll_, &QTimer::timeout, this, [this] { pollFrames(); });
        connect(connectBtn_, &QPushButton::clicked, this, [this] {
            if (connected_) disconnectDevice(); else connectDevice();
        });
        connect(clearBtn_, &QPushButton::clicked, this, [this] {
            log_->clear();
            received_ = 0;
            countLabel_->setText(QStringLiteral("已接收：0 帧"));
        });
    }

    ~CanTestWindow() override { disconnectDevice(); }

private:
    void reportError(const QString &message) {
        QMessageBox::warning(this, QStringLiteral("CAN 测试失败"), message);
    }

    void connectDevice() {
#ifndef Q_OS_WIN
        reportError(QStringLiteral("该 Demo 仅支持 Windows + ControlCAN.dll"));
#else
        const QString dllPath = QDir(QCoreApplication::applicationDirPath())
                                    .filePath(QStringLiteral("ControlCAN.dll"));
        library_.setFileName(dllPath);
        if (!library_.load()) {
            reportError(QStringLiteral("无法加载 %1\n%2\n请检查 DLL 架构、VC++ 运行库及依赖文件。")
                            .arg(dllPath, library_.errorString()));
            return;
        }
        openFn_ = reinterpret_cast<OpenDeviceFn>(library_.resolve("VCI_OpenDevice"));
        closeFn_ = reinterpret_cast<CloseDeviceFn>(library_.resolve("VCI_CloseDevice"));
        initFn_ = reinterpret_cast<InitCanFn>(library_.resolve("VCI_InitCAN"));
        startFn_ = reinterpret_cast<StartCanFn>(library_.resolve("VCI_StartCAN"));
        receiveFn_ = reinterpret_cast<ReceiveFn>(library_.resolve("VCI_Receive"));
        if (!openFn_ || !closeFn_ || !initFn_ || !startFn_ || !receiveFn_) {
            reportError(QStringLiteral("ControlCAN.dll 缺少必要的 VCI_* 导出函数。"));
            resetLibrary();
            return;
        }

        index_ = quint32(device_->currentData().toUInt());
        channelIndex_ = quint32(channel_->currentData().toUInt());
        constexpr quint32 deviceType = 4; // VCI_USBCAN2
        if (openFn_(deviceType, index_, 0) != 1) {
            reportError(QStringLiteral("VCI_OpenDevice(4, %1, 0) 失败。\n检查 USB 驱动、设备编号与供电。").arg(index_));
            resetLibrary();
            return;
        }
        deviceOpened_ = true;

        VciInitConfig cfg{};
        cfg.accCode = 0;
        cfg.accMask = 0xffffffffu;
        cfg.filter = 1; // receive all IDs
        cfg.mode = 0;   // normal mode, not loopback
        if (baud_->currentData().toInt() == 250) {
            cfg.timing0 = 0x01; cfg.timing1 = 0x1c;
        } else {
            cfg.timing0 = 0x00; cfg.timing1 = 0x1c;
        }
        if (initFn_(deviceType, index_, channelIndex_, &cfg) != 1) {
            reportError(QStringLiteral("VCI_InitCAN 初始化失败。"));
            disconnectDevice();
            return;
        }
        if (startFn_(deviceType, index_, channelIndex_) != 1) {
            reportError(QStringLiteral("VCI_StartCAN 启动通道失败。"));
            disconnectDevice();
            return;
        }

        connected_ = true;
        device_->setEnabled(false);
        channel_->setEnabled(false);
        baud_->setEnabled(false);
        connectBtn_->setText(QStringLiteral("断开连接"));
        statusLabel_->setText(QStringLiteral("● 已连接"));
        log_->appendPlainText(QStringLiteral("---- 连接成功：USBCAN-II / 设备 %1 / CAN %2 / %3 kbps ----")
                                  .arg(index_).arg(channelIndex_ + 1).arg(baud_->currentData().toInt()));
        poll_.start();
#endif
    }

    void disconnectDevice() {
        poll_.stop();
#ifdef Q_OS_WIN
        if (deviceOpened_ && closeFn_)
            closeFn_(4, index_);
        deviceOpened_ = false;
        resetLibrary();
#endif
        connected_ = false;
        device_->setEnabled(true);
        channel_->setEnabled(true);
        baud_->setEnabled(true);
        connectBtn_->setText(QStringLiteral("连接设备"));
        statusLabel_->setText(QStringLiteral("● 未连接"));
    }

    void resetLibrary() {
#ifdef Q_OS_WIN
        openFn_ = nullptr;
        closeFn_ = nullptr;
        initFn_ = nullptr;
        startFn_ = nullptr;
        receiveFn_ = nullptr;
        if (library_.isLoaded()) library_.unload();
#endif
    }

    void pollFrames() {
#ifdef Q_OS_WIN
        if (!connected_ || !receiveFn_) return;
        VciCanObj frames[256]{};
        const quint32 num = receiveFn_(4, index_, channelIndex_, frames, 256, 0);
        if (num == 0) return;
        if (num == 0xffffffffu) {
            log_->appendPlainText(QStringLiteral("---- VCI_Receive 返回错误：0xFFFFFFFF，已断开 ----"));
            disconnectDevice();
            return;
        }
        if (num > 256) return;
        QStringList lines;
        lines.reserve(int(num));
        const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
        for (quint32 i = 0; i < num; ++i) {
            const auto &f = frames[i];
            if (f.dataLen > 8) continue;
            const QByteArray data(reinterpret_cast<const char *>(f.data), f.dataLen);
            const QString id = QStringLiteral("%1").arg(f.id, f.externFlag ? 8 : 3, 16, QChar('0')).toUpper();
            lines.append(QStringLiteral("%1  %2  0x%3  DLC=%4  DATA: %5")
                             .arg(time,
                                  f.externFlag ? QStringLiteral("EXT") : QStringLiteral("STD"),
                                  id,
                                  QString::number(f.dataLen),
                                  f.remoteFlag ? QStringLiteral("<REMOTE>")
                                               : QString::fromLatin1(data.toHex(' ').toUpper())));
            ++received_;
        }
        if (!lines.isEmpty()) {
            // One batched append avoids repeatedly re-layouting the text widget.
            log_->appendPlainText(lines.join(QLatin1Char('\n')));
            countLabel_->setText(QStringLiteral("已接收：%1 帧").arg(received_));
        }
#endif
    }

    QComboBox *device_ = nullptr;
    QComboBox *channel_ = nullptr;
    QComboBox *baud_ = nullptr;
    QPushButton *connectBtn_ = nullptr;
    QPushButton *clearBtn_ = nullptr;
    QLabel *countLabel_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QPlainTextEdit *log_ = nullptr;
    QTimer poll_;
    bool connected_ = false;
    quint64 received_ = 0;
    quint32 index_ = 0;
    quint32 channelIndex_ = 0;
    QLibrary library_;
#ifdef Q_OS_WIN
    bool deviceOpened_ = false;
    OpenDeviceFn openFn_ = nullptr;
    CloseDeviceFn closeFn_ = nullptr;
    InitCanFn initFn_ = nullptr;
    StartCanFn startFn_ = nullptr;
    ReceiveFn receiveFn_ = nullptr;
#endif
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    CanTestWindow window;
    window.show();
    return app.exec();
}
