#pragma once
#include "core.h"
#include <QtWidgets>
#include <QtConcurrent>

namespace murik {
inline QFont uiFont(const QString &family, qreal points) {
    QFont font(family);
    font.setPointSizeF(points);
    return font;
}
struct Palette {
    QColor canvas, surface, text, muted, line, input, selected, hero;
    QColor accent = QColor("#C5212B"), heroText = QColor("#F5F5EF"), heroMuted = QColor("#B8B9B2");
    explicit Palette(bool dark = false);
};
class Toggle final : public QCheckBox {
    QString detail;
    Palette colors;

  public:
    Toggle(const QString &title, const QString &description, QWidget *parent = nullptr);
    void palette(const Palette &p) {
        colors = p;
        update();
    }
    QSize sizeHint() const override {
        return {550, 72};
    }

  protected:
    void paintEvent(QPaintEvent *) override;
    bool hitButton(const QPoint &pos) const override {
        return rect().contains(pos);
    }
};
class Instrument final : public QWidget {
  public:
    Palette colors;
    explicit Instrument(QWidget *p = nullptr) : QWidget(p) {
        setFixedHeight(22);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

  protected:
    void paintEvent(QPaintEvent *) override;
};
class Choice final : public QComboBox {
  public:
    using QComboBox::QComboBox;

  protected:
    void paintEvent(QPaintEvent *e) override {
        QComboBox::paintEvent(e);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(
            QPen(palette().color(QPalette::Text), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        int x = width() - 18, y = height() / 2;
        QPolygonF path;
        path << QPointF(x - 4, y - 2) << QPointF(x, y + 2) << QPointF(x + 4, y - 2);
        p.drawPolyline(path);
    }
};
struct Work {
    QString error, status, kind;
    Preferences preferences;
    State state;
    std::vector<Adapter> adapters;
    std::optional<BenchmarkRun> run;
    bool configured = false, healthy = false, startupEnabled = false, startupCurrent = false;
};
class CheckDelegate final : public QStyledItemDelegate {
  public:
    Palette colors;
    explicit CheckDelegate(QObject *p = nullptr) : QStyledItemDelegate(p) {}
    void paint(QPainter *, const QStyleOptionViewItem &, const QModelIndex &) const override;
    bool editorEvent(QEvent *, QAbstractItemModel *, const QStyleOptionViewItem &,
                     const QModelIndex &) override;
};
class Window final : public QWidget {
    Storage &store;
    Network &network;
    Probe &probe;
    Engine engine;
    Benchmarks benchmarks;
    Policy policy;
    Preferences preferences;
    State state;
    std::vector<Adapter> adapters;
    Palette colors;
    bool preview, startup, loaded = false, busy = false, polling = false, disconnecting = false,
                           exiting = false, filling = false, actual = false, initialFailed = false;
    qint64 nextRestore = 0;
    Cancel cancel;
    QFutureWatcher<Work> workWatcher, pollWatcher;
    std::function<void()> afterPoll;
    QTimer timer;
    QSystemTrayIcon tray;
    QPushButton *homeNav, *settingsNav, *trayButton, *best, *disconnect, *manual, *refresh, *save,
        *serversTab, *optionsTab, *chooseDns;
    QLabel *liveState, *liveName, *address, *networkName, *remembered, *hint;
    QPlainTextEdit *status;
    QProgressBar *progress;
    QStackedWidget *pages, *settingPages;
    QTableWidget *results;
    QComboBox *profileBox, *adapterBox;
    Toggle *darkTheme, *startupCheck, *startHidden, *autoConnect, *autoReconnect, *followNetwork,
        *ipv4Only;
    Instrument *instrument;
    CheckDelegate *checks;
    QScrollArea *optionsScroll;
    QString dotFamily;
    void build();
    void applyTheme();
    void updateUi();
    void setAdapters(const std::vector<Adapter> &);
    void fillResults(const std::optional<BenchmarkRun> &);
    Preferences selection() const;
    void perform(const QString &, std::function<void(Work &, const Cancel &)>);
    void finished();
    void initialize();
    void monitor();
    void polled();
    void connectSelected(bool automatic = false, std::optional<Adapter> a = {});
    void pickBest();
    void restore();
    void saveOptions();
    void appearance();
    void exclusion(int row);
    void showPage(bool settings);
    void showSection(bool options);
    void setStatus(const QString &);
    void minimizeToTray();
    void openWindow();
    void exitApp();
    friend QStringList runInterfaceTests();
    friend int runTrayProcessTest(const QString &result);

  public:
    Window(Storage &, Network &, Probe &, bool preview = false, bool startup = false);
    ~Window() override;
    bool ready() const {
        return loaded;
    }
    bool idle() const {
        return !busy && !polling;
    }
    void screenshots(const QString &result);
    bool testMode() const {
        return preview;
    }

  protected:
    void closeEvent(QCloseEvent *) override;
    void changeEvent(QEvent *) override;
};
} // namespace murik
