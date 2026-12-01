#include "window.h"
#include <windows.h>
#include <dwmapi.h>

namespace murik {
Palette::Palette(bool dark) {
    canvas = QColor(dark ? "#101110" : "#F2F1ED");
    surface = QColor(dark ? "#1D1F1D" : "#FCFCF9");
    text = QColor(dark ? "#F2F1ED" : "#171817");
    muted = QColor(dark ? "#B7B9B0" : "#60615B");
    line = QColor(dark ? "#3B3D38" : "#D6D6D0");
    input = QColor(dark ? "#7B7E74" : "#888A82");
    selected = QColor(dark ? "#343732" : "#E4E4DE");
    hero = QColor(dark ? "#080908" : "#171817");
}
Toggle::Toggle(const QString &title, const QString &description, QWidget *parent)
    : QCheckBox(title, parent), detail(description) {
    setAccessibleName(title);
    setAccessibleDescription(description);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMinimumHeight(72);
    setCursor(Qt::PointingHandCursor);
}
void Toggle::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QColor ink = isEnabled() ? colors.text : colors.muted;
    p.setPen(ink);
    QFont f("Segoe UI", 11);
    p.setFont(f);
    p.drawText(QRect(0, 7, width() - 72, 25), Qt::AlignVCenter | Qt::TextSingleLine, text());
    p.setFont(uiFont("Segoe UI", 9.5));
    p.setPen(colors.muted);
    p.drawText(QRect(0, 32, width() - 72, 36), Qt::TextWordWrap, detail);
    QRectF track(width() - 49, 18, 44, 24);
    p.setBrush(isChecked() ? colors.text : colors.line);
    p.setPen(isChecked() ? colors.text : colors.input);
    p.drawRoundedRect(track, 12, 12);
    p.setPen(Qt::NoPen);
    p.setBrush(isChecked() ? colors.canvas : Qt::white);
    p.drawEllipse(QRectF(isChecked() ? width() - 27 : width() - 45, 22, 16, 16));
    if (hasFocus()) {
        QPen focus(colors.accent, 1, Qt::DashLine);
        p.setPen(focus);
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(rect().adjusted(1, 1, -2, -2), 4, 4);
    }
}
void Instrument::paintEvent(QPaintEvent *) {
    QPainter p(this);
    for (int x = 0, i = 0; x < width(); x += 12, i++) {
        p.setPen(QPen(x > width() - 48 ? colors.accent : colors.input, 2));
        p.drawLine(x, height() - (i % 5 == 0 ? 12 : 6), x, height());
    }
}
void CheckDelegate::paint(QPainter *p, const QStyleOptionViewItem &o,
                          const QModelIndex &index) const {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->fillRect(o.rect, o.state & QStyle::State_Selected ? colors.selected : colors.canvas);
    QRectF box(o.rect.center().x() - 8.5, o.rect.center().y() - 8.5, 17, 17);
    bool checked = index.data(Qt::CheckStateRole).toInt() == Qt::Checked;
    p->setBrush(checked ? colors.text : colors.surface);
    p->setPen(checked ? colors.text : colors.input);
    p->drawRoundedRect(box, 4, 4);
    if (checked) {
        QPen pen(colors.canvas, 2);
        pen.setCapStyle(Qt::RoundCap);
        p->setPen(pen);
        p->drawLine(QPointF(box.x() + 4, box.y() + 8), QPointF(box.x() + 7, box.y() + 12));
        p->drawLine(QPointF(box.x() + 7, box.y() + 12), QPointF(box.x() + 13, box.y() + 5));
    }
    p->setPen(colors.line);
    p->drawLine(o.rect.bottomLeft(), o.rect.bottomRight());
    if (o.state & QStyle::State_HasFocus) {
        p->setPen(QPen(colors.text, 1, Qt::DashLine));
        p->setBrush(Qt::NoBrush);
        p->drawRect(o.rect.adjusted(2, 2, -3, -3));
    }
    p->restore();
}
bool CheckDelegate::editorEvent(QEvent *event, QAbstractItemModel *model,
                                const QStyleOptionViewItem &option, const QModelIndex &index) {
    if (!(index.flags() & Qt::ItemIsEnabled) || !(index.flags() & Qt::ItemIsUserCheckable))
        return false;
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)
        return static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton;
    bool activate = event->type() == QEvent::MouseButtonRelease &&
                    static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton &&
                    option.rect.contains(static_cast<QMouseEvent *>(event)->position().toPoint());
    if (event->type() == QEvent::KeyPress) {
        int key = static_cast<QKeyEvent *>(event)->key();
        activate = key == Qt::Key_Space || key == Qt::Key_Select;
    }
    if (!activate)
        return false;
    return model->setData(
        index, index.data(Qt::CheckStateRole).toInt() == Qt::Checked ? Qt::Unchecked : Qt::Checked,
        Qt::CheckStateRole);
}
static QLabel *label(const QString &text, const QFont &font, const QString &name = {}) {
    auto l = new QLabel(text);
    l->setFont(font);
    l->setObjectName(name);
    return l;
}
static QPushButton *button(const QString &text, int width = 0, int height = 42) {
    auto b = new QPushButton(text);
    b->setMinimumHeight(height);
    if (width)
        b->setFixedWidth(width);
    b->setCursor(Qt::PointingHandCursor);
    b->setAccessibleName(text);
    return b;
}
static QFrame *surface(const QString &id = "Surface") {
    auto f = new QFrame;
    f->setObjectName(id);
    return f;
}
Window::Window(Storage &s, Network &n, Probe &p, bool view, bool boot)
    : store(s), network(n), probe(p), engine(s, n, p), benchmarks{s, p},
      preferences(s.preferences()), colors(preferences.dark), preview(view), startup(boot) {
    int fontId = QFontDatabase::addApplicationFont(":/brand/MurikDot.ttf");
    auto families = QFontDatabase::applicationFontFamilies(fontId);
    if (families.isEmpty())
        throw Error("Не удалось загрузить Murik Dot");
    dotFamily = families.front();
    setWindowTitle("Murik DNS 3.0.1" + (preview ? QString(" — просмотр") : QString()));
    setWindowIcon(QIcon(":/brand/Murik.ico"));
    setObjectName("Root");
    setFont(uiFont("Segoe UI", 10.5));
    resize(1140, 820);
    setMinimumSize(1040, 700);
    build();
    applyTheme();
    QObject::connect(&workWatcher, &QFutureWatcher<Work>::finished, this, [this]() { finished(); });
    QObject::connect(&pollWatcher, &QFutureWatcher<Work>::finished, this, [this]() { polled(); });
    auto menu = new QMenu(this);
    menu->addAction("Открыть", this, [this]() { openWindow(); });
    menu->addAction("Отключить DNS", this, [this]() { restore(); });
    menu->addAction("Выход", this, [this]() { exitApp(); });
    tray.setIcon(windowIcon());
    tray.setToolTip("Murik DNS 3.0.1");
    tray.setContextMenu(menu);
    QObject::connect(&tray, &QSystemTrayIcon::activated, this, [this](auto reason) {
        if (reason == QSystemTrayIcon::DoubleClick)
            openWindow();
    });
    if (!preview)
        tray.show();
    timer.setInterval(3000);
    QObject::connect(&timer, &QTimer::timeout, this, [this]() { monitor(); });
    QTimer::singleShot(0, this, [this]() { initialize(); });
    updateUi();
}
Window::~Window() {
    timer.stop();
    if (cancel)
        cancel->store(true);
    workWatcher.waitForFinished();
    pollWatcher.waitForFinished();
    tray.hide();
}
void Window::build() {
    auto outer = new QVBoxLayout(this);
    outer->setContentsMargins(28, 18, 28, 10);
    outer->setSpacing(8);
    auto top = new QWidget;
    top->setFixedHeight(66);
    auto topLayout = new QHBoxLayout(top);
    topLayout->setContentsMargins(0, 0, 0, 0);
    topLayout->setSpacing(10);
    auto icon = new QLabel;
    icon->setFixedSize(38, 38);
    icon->setPixmap(windowIcon().pixmap(38, 38));
    topLayout->addWidget(icon, 0, Qt::AlignTop);
    auto brand = label("MURIK DNS", QFont(dotFamily, 22));
    topLayout->addWidget(brand, 1, Qt::AlignTop);
    homeNav = button("Подключение", 154);
    settingsNav = button("Настройки", 140);
    trayButton = button("В трей", 110);
    topLayout->addWidget(homeNav, 0, Qt::AlignTop);
    topLayout->addWidget(settingsNav, 0, Qt::AlignTop);
    topLayout->addWidget(trayButton, 0, Qt::AlignTop);
    outer->addWidget(top);
    pages = new QStackedWidget;
    outer->addWidget(pages, 1);
    hint = label("В трей: кнопка, сворачивание или × · Открыть: двойной щелчок по значку",
                 QFont("Segoe UI", 9), "Muted");
    hint->setMinimumHeight(26);
    outer->addWidget(hint);
    auto home = new QWidget;
    pages->addWidget(home);
    auto layout = new QVBoxLayout(home);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto heading = new QWidget;
    heading->setFixedHeight(69);
    auto headingLayout = new QHBoxLayout(heading);
    headingLayout->setContentsMargins(0, 0, 0, 0);
    headingLayout->addWidget(label("ПОДКЛЮЧЕНИЕ", QFont(dotFamily, 27)), 1, Qt::AlignTop);
    networkName = label("ChatGPT + Claude", uiFont("Consolas", 9.5), "Muted");
    networkName->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    headingLayout->addWidget(networkName);
    layout->addWidget(heading);
    auto hero = surface("Hero");
    auto heroLayout = new QVBoxLayout(hero);
    heroLayout->setContentsMargins(34, 28, 34, 24);
    heroLayout->setSpacing(0);
    liveState = label("○ ГОТОВ К ПОДКЛЮЧЕНИЮ", QFont("Consolas", 11), "LiveState");
    liveState->setFixedHeight(35);
    liveState->setAlignment(Qt::AlignCenter);
    heroLayout->addWidget(liveState);
    auto identity = new QWidget;
    auto identityLayout = new QVBoxLayout(identity);
    identityLayout->setContentsMargins(0, 0, 0, 0);
    identityLayout->setSpacing(0);
    identityLayout->addStretch();
    liveName = label(preferences.profile, QFont(dotFamily, 27), "LiveName");
    liveName->setMinimumHeight(48);
    liveName->setAlignment(Qt::AlignCenter);
    liveName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    identityLayout->addWidget(liveName);
    address = label({}, QFont("Consolas", 12), "Address");
    address->setFixedHeight(32);
    address->setAlignment(Qt::AlignCenter);
    identityLayout->addWidget(address);
    identityLayout->addStretch();
    heroLayout->addWidget(identity, 1);
    best = button("Подобрать и подключить", 370, 54);
    best->setObjectName("Primary");
    best->setFont(QFont("Segoe UI", 12, QFont::Bold));
    heroLayout->addSpacing(8);
    heroLayout->addWidget(best, 0, Qt::AlignHCenter);
    heroLayout->addSpacing(12);
    disconnect = button("Отключить", 190, 33);
    disconnect->setObjectName("Disconnect");
    heroLayout->addWidget(disconnect, 0, Qt::AlignHCenter);
    instrument = new Instrument;
    heroLayout->addWidget(instrument);
    layout->addWidget(hero, 1);
    auto bottom = new QWidget;
    bottom->setFixedHeight(155);
    auto bottomLayout = new QVBoxLayout(bottom);
    bottomLayout->setContentsMargins(3, 18, 3, 0);
    bottomLayout->setSpacing(9);
    progress = new QProgressBar;
    progress->setFixedHeight(3);
    progress->setRange(0, 1);
    progress->setTextVisible(false);
    bottomLayout->addWidget(progress);
    auto manage = button("DNS-серверы и исключения  →", 0, 36);
    manage->setObjectName("Quiet");
    auto actions = new QHBoxLayout;
    actions->addWidget(manage, 1);
    chooseDns = button("Выбрать DNS вручную", 246, 36);
    chooseDns->setObjectName("Quiet");
    actions->addWidget(chooseDns);
    bottomLayout->addLayout(actions);
    QObject::connect(chooseDns, &QPushButton::clicked, this, [this]() {
        showPage(true);
        showSection(false);
        profileBox->setFocus();
        profileBox->showPopup();
    });
    status = new QPlainTextEdit;
    status->setObjectName("Status");
    status->setReadOnly(true);
    status->setFont(QFont("Segoe UI", 11));
    status->setFrameShape(QFrame::NoFrame);
    status->setAccessibleName("Состояние подключения");
    bottomLayout->addWidget(status, 1);
    layout->addWidget(bottom);
    auto settings = new QWidget;
    pages->addWidget(settings);
    auto settingsLayout = new QVBoxLayout(settings);
    settingsLayout->setContentsMargins(0, 0, 0, 0);
    settingsLayout->setSpacing(0);
    auto title = label("НАСТРОЙКИ", QFont(dotFamily, 27));
    title->setFixedHeight(72);
    title->setAlignment(Qt::AlignTop);
    settingsLayout->addWidget(title);
    auto tabs = new QWidget;
    tabs->setFixedHeight(54);
    auto tabsLayout = new QHBoxLayout(tabs);
    tabsLayout->setContentsMargins(0, 0, 0, 12);
    tabsLayout->setSpacing(8);
    serversTab = button("DNS-серверы", 180, 42);
    optionsTab = button("Подключение и запуск", 240, 42);
    tabsLayout->addWidget(serversTab);
    tabsLayout->addWidget(optionsTab);
    tabsLayout->addStretch();
    settingsLayout->addWidget(tabs);
    settingPages = new QStackedWidget;
    settingsLayout->addWidget(settingPages, 1);
    auto serverPage = new QWidget;
    settingPages->addWidget(serverPage);
    auto serverLayout = new QHBoxLayout(serverPage);
    serverLayout->setContentsMargins(0, 0, 0, 0);
    serverLayout->setSpacing(19);
    auto rating = new QWidget;
    auto ratingLayout = new QVBoxLayout(rating);
    ratingLayout->setContentsMargins(0, 0, 0, 0);
    ratingLayout->setSpacing(0);
    auto tableHeader = new QWidget;
    tableHeader->setFixedHeight(40);
    auto tableHeading = new QHBoxLayout(tableHeader);
    tableHeading->setContentsMargins(0, 0, 0, 0);
    tableHeading->addWidget(label("Серверы", QFont("Segoe UI", 16)));
    tableHeading->addStretch();
    tableHeading->addWidget(label("ЗАДЕРЖКА / МС", QFont("Consolas", 9), "Muted"));
    ratingLayout->addWidget(tableHeader);
    results = new QTableWidget(static_cast<int>(profiles().size()), 7);
    checks = new CheckDelegate(results);
    results->setItemDelegateForColumn(6, checks);
    results->setAccessibleName("DNS-серверы, результаты и исключения");
    results->setHorizontalHeaderLabels(
        {"DNS", "Пинг", "DNS", "ChatGPT", "Claude", "Результат", "Исключить"});
    results->verticalHeader()->hide();
    results->horizontalHeaderItem(0)->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    results->setSelectionBehavior(QAbstractItemView::SelectRows);
    results->setSelectionMode(QAbstractItemView::SingleSelection);
    results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    results->setWordWrap(true);
    results->setShowGrid(false);
    results->setFrameShape(QFrame::NoFrame);
    results->horizontalHeader()->setMinimumSectionSize(42);
    results->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    results->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    results->setColumnWidth(0, 225);
    results->horizontalHeader()->setMinimumHeight(34);
    results->verticalHeader()->setDefaultSectionSize(44);
    ratingLayout->addWidget(results, 1);
    remembered = label("Сохранённых результатов для этой сети нет.", QFont("Segoe UI", 9), "Muted");
    remembered->setFixedHeight(39);
    remembered->setWordWrap(true);
    ratingLayout->addWidget(remembered);
    serverLayout->addWidget(rating, 1);
    auto manualFrame = surface();
    manualFrame->setFixedWidth(274);
    auto manualLayout = new QVBoxLayout(manualFrame);
    manualLayout->setContentsMargins(17, 17, 17, 17);
    manualLayout->setSpacing(0);
    manualLayout->addWidget(label("ВРУЧНУЮ", QFont(dotFamily, 17)));
    manualLayout->addSpacing(19);
    manualLayout->addWidget(label("DNS", uiFont("Consolas", 9.5), "Muted"));
    manualLayout->addSpacing(6);
    profileBox = new Choice;
    profileBox->setAccessibleName("DNS вручную");
    profileBox->setMinimumHeight(44);
    for (const auto &p : profiles())
        profileBox->addItem(p.name);
    profileBox->setCurrentText(preferences.profile);
    manualLayout->addWidget(profileBox);
    manualLayout->addSpacing(17);
    manualLayout->addWidget(label("СЕТЬ", uiFont("Consolas", 9.5), "Muted"));
    manualLayout->addSpacing(6);
    adapterBox = new Choice;
    adapterBox->setMinimumHeight(44);
    adapterBox->setAccessibleName("Сетевой адаптер");
    manualLayout->addWidget(adapterBox);
    manualLayout->addSpacing(20);
    manual = button("Подключить", 0, 43);
    manualLayout->addWidget(manual);
    manualLayout->addSpacing(9);
    refresh = button("Обновить сеть", 0, 37);
    refresh->setObjectName("Quiet");
    manualLayout->addWidget(refresh);
    manualLayout->addStretch();
    serverLayout->addWidget(manualFrame);
    auto options = surface();
    settingPages->addWidget(options);
    auto optionsLayout = new QVBoxLayout(options);
    optionsLayout->setContentsMargins(25, 20, 25, 20);
    optionsLayout->setSpacing(0);
    optionsScroll = new QScrollArea;
    optionsScroll->setObjectName("OptionsScroll");
    optionsScroll->setWidgetResizable(true);
    optionsScroll->setFrameShape(QFrame::NoFrame);
    optionsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto body = new QWidget;
    auto optionsBody = new QVBoxLayout(body);
    optionsBody->setContentsMargins(0, 0, 18, 0);
    optionsBody->setSpacing(6);
    darkTheme = new Toggle("Тёмная тема", "Сохраняется сразу.");
    startupCheck = new Toggle("Запуск с Windows", "После входа в систему.");
    startHidden = new Toggle("Запускать в трее", "При запуске с Windows, без открытия окна.");
    autoConnect =
        new Toggle("Подключаться при запуске", "Подключать сохранённый DNS без нового подбора.");
    autoReconnect =
        new Toggle("Восстанавливать подключение", "Повторять подключение после потери связи.");
    followNetwork =
        new Toggle("Переходить на активную сеть", "При смене Wi-Fi или подключении Ethernet.");
    ipv4Only =
        new Toggle("Отключать IPv6", "Восстанавливать исходное состояние при отключении DNS.");
    for (auto option : {darkTheme, startupCheck, startHidden, autoConnect, autoReconnect,
                        followNetwork, ipv4Only}) {
        if (option == startupCheck || option == autoReconnect) {
            auto section = label(option == startupCheck ? "Запуск" : "Сеть", QFont("Segoe UI", 14));
            section->setMinimumHeight(37);
            optionsBody->addWidget(section);
        }
        optionsBody->addWidget(option);
    }
    auto explanation = label("Подбор серверов — только по твоей кнопке.\nПосле потери сети "
                             "восстанавливается выбранный DNS.",
                             QFont("Segoe UI", 10), "Muted");
    explanation->setWordWrap(true);
    optionsBody->addWidget(explanation);
    optionsBody->addStretch();
    optionsScroll->setWidget(body);
    optionsLayout->addWidget(optionsScroll, 1);
    save = button("Сохранить настройки", 244, 44);
    save->setObjectName("Primary");
    optionsLayout->addSpacing(14);
    optionsLayout->addWidget(save, 0, Qt::AlignLeft);
    darkTheme->setChecked(preferences.dark);
    startHidden->setChecked(preferences.startMinimized);
    autoConnect->setChecked(preferences.autoConnect);
    autoReconnect->setChecked(preferences.autoReconnect);
    followNetwork->setChecked(preferences.followNetwork);
    ipv4Only->setChecked(preferences.ipv4Only);
    QObject::connect(homeNav, &QPushButton::clicked, this, [this]() { showPage(false); });
    QObject::connect(settingsNav, &QPushButton::clicked, this, [this]() { showPage(true); });
    QObject::connect(manage, &QPushButton::clicked, this, [this]() {
        showPage(true);
        showSection(false);
    });
    QObject::connect(serversTab, &QPushButton::clicked, this, [this]() { showSection(false); });
    QObject::connect(optionsTab, &QPushButton::clicked, this, [this]() { showSection(true); });
    QObject::connect(trayButton, &QPushButton::clicked, this, [this]() { minimizeToTray(); });
    QObject::connect(best, &QPushButton::clicked, this, [this]() { pickBest(); });
    QObject::connect(manual, &QPushButton::clicked, this, [this]() { connectSelected(); });
    QObject::connect(disconnect, &QPushButton::clicked, this, [this]() { restore(); });
    QObject::connect(save, &QPushButton::clicked, this, [this]() { saveOptions(); });
    QObject::connect(refresh, &QPushButton::clicked, this, [this]() {
        if (busy || afterPoll)
            return;
        perform("refresh", [this](Work &r, const Cancel &) {
            r.adapters = network.adapters();
            r.status = "Список подключений обновлён.";
        });
    });
    QObject::connect(darkTheme, &QCheckBox::toggled, this, [this]() { appearance(); });
    QObject::connect(startupCheck, &QCheckBox::toggled, this, [this]() { updateUi(); });
    QObject::connect(profileBox, &QComboBox::currentTextChanged, this, [this](const QString &text) {
        profileBox->setToolTip(text);
        updateUi();
    });
    QObject::connect(adapterBox, &QComboBox::currentIndexChanged, this, [this]() {
        if (!filling) {
            updateUi();
            auto i = adapterBox->currentIndex();
            fillResults(i >= 0 && i < static_cast<int>(adapters.size())
                            ? benchmarks.remembered(adapters[static_cast<size_t>(i)])
                            : std::nullopt);
        }
    });
    QObject::connect(results, &QTableWidget::cellClicked, this, [this](int row, int column) {
        if (column == 6 || busy || disconnecting)
            return;
        profileBox->setCurrentText(results->item(row, 0)->data(Qt::UserRole).toString());
    });
    QObject::connect(results, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (!filling && item->column() == 6)
            exclusion(item->row());
    });
    fillResults({});
    showPage(false);
    showSection(false);
}
void Window::applyTheme() {
    QSignalBlocker blocker(results);
    colors = Palette(preferences.dark);
    auto c = [](const QColor &color) { return color.name(); };
    QString css =
        QString(
            "QWidget{color:%1;background:transparent;}QWidget#Root{background:%2;}QLabel#Muted{"
            "color:%3;}QFrame#Surface{background:%4;border:1px solid "
            "%5;border-radius:20px;}QFrame#Hero{background:%6;border-radius:28px;}QFrame#Hero "
            "QLabel{color:%7;}QLabel#LiveState,QLabel#Address{color:%8;}QPushButton{background:%4;"
            "color:%1;border:1px solid %9;border-radius:21px;padding:6px "
            "12px;font-weight:600;}QPushButton:hover{background:%10;}QPushButton:pressed{"
            "background:%5;}QPushButton:focus{border:2px solid "
            "%1;}QPushButton[selected=\"true\"]{background:%1;color:%2;}QPushButton#Primary{"
            "background:#C5212B;color:white;border:none;}QPushButton#Primary:hover{background:#"
            "D12B35;}QPushButton#Primary:pressed{background:#AB1822;}QPushButton#Disconnect{border-"
            "radius:16px;background:%6;color:%7;border:none;font-weight:400;}QPushButton#"
            "Disconnect:hover{background:#30312E;}QPushButton:disabled{background:%5;color:%3;"
            "border:none;}QPushButton#Disconnect:disabled{background:#30312E;color:%8;}QPushButton#"
            "Quiet{border:none;border-radius:18px;}QComboBox{background:%4;color:%1;border:1px "
            "solid %9;border-radius:11px;padding:0px "
            "12px;}QComboBox::drop-down{border:none;width:24px;}QComboBox::down-arrow{image:none;}"
            "QComboBox "
            "QAbstractItemView{background:%4;color:%1;selection-background-color:%10;selection-"
            "color:%1;padding:4px;border:1px solid "
            "%9;}QTableWidget{background:%2;alternate-background-color:%2;color:%1;selection-"
            "background-color:%10;selection-color:%1;border:none;}QTableWidget::item{border-bottom:"
            "1px solid "
            "%5;padding:4px;}QHeaderView::section{background:%2;color:%3;border:none;padding:4px;"
            "font-size:13px;}QTableWidget::indicator{width:17px;height:17px;}QTableWidget::"
            "indicator:unchecked{background:%4;border:1px solid "
            "%9;border-radius:4px;}QTableWidget::indicator:checked{background:%1;border:1px solid "
            "%1;border-radius:4px;}QPlainTextEdit#Status{background:%2;color:%3;border:none;}"
            "QScrollArea#OptionsScroll{background:%4;border:none;}QScrollBar:vertical{background:%"
            "5;width:6px;margin:0;}QScrollBar::handle:vertical{background:%9;min-height:32px;}"
            "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}QScrollBar::add-"
            "page:vertical,QScrollBar::sub-page:vertical{background:none;}QProgressBar{background:%"
            "5;border:none;}QProgressBar::chunk{background:#C5212B;}QToolTip{background:%4;color:%"
            "1;border:1px solid %9;}")
            .arg(c(colors.text), c(colors.canvas), c(colors.muted), c(colors.surface),
                 c(colors.line), c(colors.hero), c(colors.heroText), c(colors.heroMuted),
                 c(colors.input), c(colors.selected));
    setStyleSheet(css);
    QPalette palette = qApp->palette();
    palette.setColor(QPalette::Window, colors.canvas);
    palette.setColor(QPalette::WindowText, colors.text);
    palette.setColor(QPalette::Base, colors.canvas);
    palette.setColor(QPalette::Text, colors.text);
    palette.setColor(QPalette::Button, colors.surface);
    palette.setColor(QPalette::ButtonText, colors.text);
    palette.setColor(QPalette::Highlight, colors.selected);
    palette.setColor(QPalette::HighlightedText, colors.text);
    setPalette(palette);
    results->setPalette(palette);
    for (auto option : {darkTheme, startupCheck, startHidden, autoConnect, autoReconnect,
                        followNetwork, ipv4Only})
        option->palette(colors);
    checks->colors = colors;
    instrument->colors = colors;
    instrument->update();
    int dark = preferences.dark ? 1 : 0;
    COLORREF caption = RGB(colors.canvas.red(), colors.canvas.green(), colors.canvas.blue()),
             text = RGB(colors.text.red(), colors.text.green(), colors.text.blue());
    auto handle = reinterpret_cast<HWND>(winId());
    DwmSetWindowAttribute(handle, 20, &dark, sizeof(dark));
    DwmSetWindowAttribute(handle, 35, &caption, sizeof(caption));
    DwmSetWindowAttribute(handle, 36, &text, sizeof(text));
    for (int row = 0; row < results->rowCount(); row++)
        for (int column = 0; column < results->columnCount(); column++)
            if (auto item = results->item(row, column)) {
                item->setBackground(colors.canvas);
                item->setForeground(colors.text);
            }
    update();
}
void Window::showPage(bool settings) {
    pages->setCurrentIndex(settings ? 1 : 0);
    homeNav->setProperty("selected", !settings);
    settingsNav->setProperty("selected", settings);
    for (auto b : {homeNav, settingsNav}) {
        b->style()->unpolish(b);
        b->style()->polish(b);
    }
    if (settings)
        showSection(false);
}
void Window::showSection(bool options) {
    settingPages->setCurrentIndex(options ? 1 : 0);
    serversTab->setProperty("selected", !options);
    optionsTab->setProperty("selected", options);
    for (auto b : {serversTab, optionsTab}) {
        b->style()->unpolish(b);
        b->style()->polish(b);
    }
}
void Window::setStatus(const QString &text) {
    status->setPlainText(text);
    if (!preview)
        store.log(text);
}
void Window::setAdapters(const std::vector<Adapter> &all) {
    QString selected = adapterBox->currentData().toString();
    if (selected.isEmpty())
        selected = preferences.adapterGuid;
    adapters = all;
    filling = true;
    QSignalBlocker blocker(adapterBox);
    adapterBox->clear();
    int index = -1;
    for (size_t i = 0; i < adapters.size(); i++) {
        const auto &a = adapters[i];
        adapterBox->addItem(a.name + (a.up ? QString() : " (нет связи)"), a.guid);
        if (guidKey(a.guid) == guidKey(selected))
            index = static_cast<int>(i);
    }
    if (index < 0 && !adapters.empty() && preferences.followNetwork)
        index = 0;
    adapterBox->setCurrentIndex(index);
    filling = false;
    updateUi();
}
Preferences Window::selection() const {
    auto selected = preferences;
    auto f = findProfile(profileBox->currentText());
    if (!f)
        throw Error("Выбери DNS-профиль");
    selected.profile = f->name;
    selected.adapterGuid = guidKey(adapterBox->currentData().toString());
    selected.autoConnect = autoConnect->isChecked();
    selected.startMinimized = startHidden->isChecked();
    selected.autoReconnect = autoReconnect->isChecked();
    selected.followNetwork = followNetwork->isChecked();
    selected.ipv4Only = ipv4Only->isChecked();
    if ((selected.autoConnect || selected.autoReconnect) && selected.adapterGuid.isEmpty())
        throw Error("Выбери сетевой адаптер");
    return selected;
}
void Window::updateUi() {
    bool locked = busy || bool(afterPoll) || disconnecting;
    for (auto widget : std::initializer_list<QWidget *>{
             profileBox, adapterBox, refresh, save, startupCheck, startHidden, autoConnect,
             autoReconnect, followNetwork, ipv4Only, darkTheme})
        widget->setEnabled(!locked && (!preview || widget == profileBox || widget == adapterBox ||
                                       widget == refresh || widget == darkTheme));
    startHidden->setEnabled(!preview && !locked && startupCheck->isChecked());
    best->setEnabled(!locked && loaded);
    manual->setEnabled(!preview && !locked && loaded && adapterBox->currentIndex() >= 0 &&
                       adapters[static_cast<size_t>(adapterBox->currentIndex())].up);
    disconnect->setEnabled(!preview && !disconnecting &&
                           (busy || bool(afterPoll) || policy.wanted || state.active ||
                            !state.adapters.empty() || state.global.has_value() ||
                            !state.doh.empty() || initialFailed));
    results->setEnabled(!locked);
    progress->setRange(0, locked ? 0 : 1);
    best->setText(busy ? "Проверяю подключение…" : "Подобрать и подключить");
    auto name = actual && state.active ? state.profile : profileBox->currentText();
    liveName->setText(name);
    liveName->setToolTip(name);
    liveState->setText(disconnecting            ? "○ ОТКЛЮЧЕНИЕ"
                       : busy                   ? "○ ПРОВЕРКА ПОДКЛЮЧЕНИЯ"
                       : actual && state.active ? "● ПОДКЛЮЧЕНО"
                                                : "○ ГОТОВ К ПОДКЛЮЧЕНИЮ");
    auto f = findProfile(name);
    auto ip = actual && state.active ? state.server : preferences.preferred.value(name);
    if (ip.isEmpty() && f)
        ip = f->addresses.join(", ");
    address->setText(ip + (network.supportsDoh() ? " / DoH" : " / DNS"));
    networkName->setText(adapterBox->currentIndex() >= 0
                             ? adapters[static_cast<size_t>(adapterBox->currentIndex())].name
                             : QString("ChatGPT + Claude"));
}
void Window::fillResults(const std::optional<BenchmarkRun> &run) {
    filling = true;
    QMap<QString, Measurement> byName;
    if (run)
        for (const auto &m : run->results)
            byName[m.profile] = m;
    std::vector<const Profile *> ordered;
    QMap<QString, int> ranks;
    if (run) {
        auto ranked = Benchmarks::rank(run->results, preferences.excluded);
        for (size_t i = 0; i < ranked.size(); i++)
            ranks[ranked[i].profile] = static_cast<int>(i) + 1;
    }
    for (const auto &p : profiles())
        ordered.push_back(&p);
    if (run)
        std::stable_sort(ordered.begin(), ordered.end(), [&](auto a, auto b) {
            int aa = ranks.value(a->name, INT_MAX), bb = ranks.value(b->name, INT_MAX);
            return aa < bb;
        });
    for (size_t i = 0; i < ordered.size(); i++) {
        int row = static_cast<int>(i);
        const auto &p = *ordered[i];
        auto m = byName.value(p.name);
        bool excluded = preferences.excluded.contains(p.name);
        auto metric = [](auto v) { return v ? QString::number(*v, 'f', 0) : QString("—"); };
        QStringList values{p.name,
                           metric(m.ping),
                           metric(m.dns),
                           metric(m.chat),
                           metric(m.claude),
                           excluded ? QString("Исключён")
                           : byName.contains(p.name)
                               ? m.usable() ? ranks.value(p.name, 4) <= 3
                                                  ? QString("Лучший #%1").arg(ranks.value(p.name))
                                                  : QString("Доступен")
                                            : m.error
                               : QString(),
                           QString()};
        for (int c = 0; c < 7; c++) {
            auto item = new QTableWidgetItem(values[c]);
            item->setData(Qt::UserRole, p.name);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable |
                           (c == 6 ? Qt::ItemIsUserCheckable : Qt::NoItemFlags));
            if (c == 6)
                item->setCheckState(excluded ? Qt::Checked : Qt::Unchecked);
            else if (c >= 1 && c <= 4) {
                item->setFont(QFont("Consolas", 10));
                item->setTextAlignment(Qt::AlignCenter);
            }
            item->setBackground(colors.canvas);
            item->setForeground(colors.text);
            if (c == 0)
                item->setToolTip(p.name + "\n" + p.addresses.join(", ") + "\n" + m.error);
            results->setItem(row, c, item);
        }
    }
    if (run) {
        remembered->setText("Проверено: " +
                            QDateTime::fromString(run->checkedAt, Qt::ISODateWithMs)
                                .toLocalTime()
                                .toString("dd.MM HH:mm:ss") +
                            (run->best.isEmpty() ? QString() : " · Лучший: " + run->best.front()));
    } else
        remembered->setText("Сохранённых результатов для этой сети нет.");
    filling = false;
}
void Window::perform(const QString &kind, std::function<void(Work &, const Cancel &)> function) {
    if (busy || afterPoll)
        return;
    if (polling) {
        afterPoll = [this, kind, function = std::move(function)]() mutable {
            perform(kind, std::move(function));
        };
        updateUi();
        return;
    }
    busy = true;
    cancel = std::make_shared<std::atomic_bool>(false);
    updateUi();
    auto token = cancel;
    auto selected = preferences;
    workWatcher.setFuture(
        QtConcurrent::run([this, kind, function = std::move(function), token, selected]() {
            Work r;
            r.kind = kind;
            r.preferences = selected;
            try {
                function(r, token);
            } catch (const std::exception &e) {
                r.error = message(e);
            } catch (...) {
                r.error = "Неизвестная ошибка операции";
            }
            r.state = engine.snapshot();
            return r;
        }));
}
void Window::initialize() {
    setStatus("Читаю настройки сети…");
    perform("init", [this](Work &r, const Cancel &) {
        r.state = engine.read();
        r.adapters = network.adapters();
        r.preferences = engine.resume(r.preferences);
        auto it = std::find_if(r.adapters.begin(), r.adapters.end(), [&](const auto &a) {
            return guidKey(a.guid) == guidKey(r.state.guid) && a.up;
        });
        r.configured = it != r.adapters.end() && engine.configured(*it, r.preferences);
        try {
            r.startupEnabled = startupEnabled();
            r.startupCurrent = startupCurrent();
        } catch (const std::exception &e) {
            store.log(message(e));
        }
        r.status = r.configured
                       ? "Текущие DNS и DoH подтверждены."
                       : "Подбери лучший DNS для ChatGPT и Claude или подключи выбранный вручную.";
    });
}
void Window::finished() {
    auto r = workWatcher.result();
    busy = false;
    cancel.reset();
    state = r.state;
    if (r.kind == "init") {
        loaded = true;
        preferences = r.preferences;
        initialFailed = !r.error.isEmpty();
        actual = r.configured;
        {
            QSignalBlocker b(profileBox);
            profileBox->setCurrentText(preferences.profile);
        }
        startupCheck->setChecked(r.startupEnabled);
        if (r.startupEnabled && !r.startupCurrent)
            hint->setText("Для автозапуска этой версии пересохрани настройки запуска.");
        setAdapters(r.adapters);
        if (!preview && (preferences.autoConnect || state.active) && r.error.isEmpty())
            policy.arm(preferences, clockMs());
        if (!preview)
            timer.start();
    } else if (r.kind == "refresh") {
        setAdapters(r.adapters);
    } else if (r.kind == "save" && r.error.isEmpty()) {
        preferences = r.preferences;
        if (policy.wanted)
            policy.update(preferences, clockMs());
    } else if ((r.kind == "connect" || r.kind == "benchmark") && r.error.isEmpty() &&
               !disconnecting && !preview) {
        preferences = r.preferences;
        actual = state.active;
        {
            QSignalBlocker b(profileBox);
            profileBox->setCurrentText(preferences.profile);
        }
        policy.arm(preferences, clockMs());
        auto a = std::find_if(adapters.begin(), adapters.end(), [&](const auto &n) {
            return guidKey(n.guid) == guidKey(state.guid);
        });
        if (a != adapters.end())
            policy.succeeded(*a, clockMs());
    } else if (r.kind == "restore") {
        actual = false;
        disconnecting = false;
        initialFailed = false;
    } else if (r.kind == "health") {
        if (r.error.isEmpty() && r.healthy)
            policy.healthy(clockMs());
        else
            policy.failed(clockMs());
    }
    if ((r.kind == "connect" || r.kind == "benchmark") && !r.error.isEmpty() && policy.wanted &&
        !disconnecting)
        policy.failed(clockMs());
    if (r.run)
        fillResults(r.run);
    else if (r.kind == "init" || r.kind == "refresh") {
        int i = adapterBox->currentIndex();
        fillResults(i >= 0 ? benchmarks.remembered(adapters[static_cast<size_t>(i)])
                           : std::nullopt);
    }
    if (!r.error.isEmpty())
        setStatus(r.error);
    else if (!r.status.isEmpty())
        setStatus(r.status);
    updateUi();
    if (disconnecting && r.kind != "restore") {
        restore();
    }
}
void Window::connectSelected(bool automatic, std::optional<Adapter> adapter) {
    if (preview || busy || afterPoll || disconnecting)
        return;
    Preferences selected;
    try {
        selected = automatic ? policy.settings : selection();
        if (!adapter) {
            int i = adapterBox->currentIndex();
            if (i < 0)
                throw Error("Выбери адаптер");
            adapter = adapters[static_cast<size_t>(i)];
        }
        if (!automatic)
            policy.arm(selected, clockMs());
        setStatus("Подключаю: " + selected.profile + "…");
        auto target = *adapter;
        perform("connect", [this, selected, target](Work &r, const Cancel &token) mutable {
            r.preferences = selected;
            r.status = engine.connect(target, r.preferences, token);
            checkCancel(token);
            store.save(r.preferences);
        });
    } catch (const std::exception &e) {
        setStatus(message(e));
    }
}
void Window::pickBest() {
    if (busy || afterPoll || disconnecting || !loaded)
        return;
    try {
        auto selected = selection();
        int i = adapterBox->currentIndex();
        if (i < 0 || !adapters[static_cast<size_t>(i)].up ||
            !adapters[static_cast<size_t>(i)].route)
            throw Error("Нет готовой сети");
        auto target = adapters[static_cast<size_t>(i)];
        setStatus("Проверяю ChatGPT и Claude через все DNS…");
        perform("benchmark", [this, selected, target](Work &r, const Cancel &token) mutable {
            auto run = benchmarks.run(target, selected, network.supportsDoh(), token);
            auto ranked = Benchmarks::rank(run.results, selected.excluded);
            r.run = run;
            if (!preview) {
                benchmarks.remember(*r.run);
                for (const auto &m : ranked)
                    selected.preferred[m.profile] = m.server;
            }
            if (ranked.empty())
                throw Error("Нет DNS с рабочим HTTPS-соединением. Подключение не изменено.");
            if (preview) {
                r.status = "Лучший: " + ranked.front().profile + ". Просмотр без подключения.";
                return;
            }
            QStringList errors;
            for (const auto &m : ranked) {
                checkCancel(token);
                selected.profile = m.profile;
                try {
                    r.status = engine.connect(target, selected, token);
                    checkCancel(token);
                    store.save(selected);
                    r.preferences = selected;
                    return;
                } catch (const Canceled &) {
                    throw;
                } catch (const std::exception &e) {
                    errors << m.profile + ": " + message(e);
                }
            }
            throw Error(errors.join('\n'));
        });
    } catch (const std::exception &e) {
        setStatus(message(e));
    }
}
void Window::restore() {
    if (preview)
        return;
    policy.stop();
    afterPoll = {};
    actual = false;
    disconnecting = true;
    if (cancel)
        cancel->store(true);
    updateUi();
    setStatus("Останавливаю подключение и возвращаю исходные настройки…");
    if (busy || polling)
        return;
    perform("restore", [this](Work &r, const Cancel &) { r.status = engine.restore(); });
}
void Window::saveOptions() {
    if (preview || busy || afterPoll || disconnecting)
        return;
    try {
        auto selected = selection();
        if (policy.wanted) {
            selected.profile = policy.settings.profile;
            selected.preferred[selected.profile] =
                policy.settings.preferred.value(selected.profile);
        }
        bool enabled = startupCheck->isChecked();
        perform("save", [this, selected, enabled](Work &r, const Cancel &) {
            auto old = store.preferences();
            store.save(selected);
            try {
                setStartup(enabled);
            } catch (...) {
                store.save(old);
                throw;
            }
            r.preferences = selected;
            r.status = "Настройки сохранены.";
        });
    } catch (const std::exception &e) {
        setStatus(message(e));
    }
}
void Window::appearance() {
    if (filling)
        return;
    auto selected = preferences;
    selected.dark = darkTheme->isChecked();
    try {
        if (!preview)
            store.save(selected);
        preferences = selected;
        applyTheme();
    } catch (const std::exception &e) {
        QSignalBlocker blocker(darkTheme);
        darkTheme->setChecked(preferences.dark);
        setStatus(message(e));
    }
}
void Window::exclusion(int row) {
    if (preview || busy || disconnecting || row < 0)
        return;
    auto selected = preferences;
    selected.excluded.clear();
    for (int r = 0; r < results->rowCount(); r++)
        if (results->item(r, 6)->checkState() == Qt::Checked)
            selected.excluded << results->item(r, 0)->data(Qt::UserRole).toString();
    try {
        store.save(selected);
        preferences = selected;
        if (policy.wanted)
            policy.settings.excluded = selected.excluded;
        filling = true;
        results->item(row, 5)->setText(
            results->item(row, 6)->checkState() == Qt::Checked ? "Исключён" : "");
        filling = false;
    } catch (const std::exception &e) {
        filling = true;
        results->item(row, 6)->setCheckState(
            preferences.excluded.contains(results->item(row, 0)->data(Qt::UserRole).toString())
                ? Qt::Checked
                : Qt::Unchecked);
        filling = false;
        setStatus(message(e));
    }
}
void Window::monitor() {
    if (preview || !loaded || busy || polling || disconnecting)
        return;
    polling = true;
    auto selected = policy.wanted ? policy.settings : preferences;
    bool wanted = policy.wanted;
    pollWatcher.setFuture(QtConcurrent::run([this, selected, wanted]() {
        Work r;
        try {
            r.adapters = network.adapters();
            if (wanted) {
                Policy chooser;
                chooser.settings = selected;
                auto a = chooser.choose(r.adapters);
                if (a)
                    r.configured = engine.configured(*a, selected);
            }
        } catch (const std::exception &e) {
            r.error = message(e);
        }
        return r;
    }));
}
void Window::polled() {
    auto r = pollWatcher.result();
    polling = false;
    if (disconnecting) {
        restore();
        return;
    }
    if (afterPoll) {
        auto pending = std::move(afterPoll);
        afterPoll = {};
        pending();
        return;
    }
    if (!r.error.isEmpty()) {
        store.log(r.error);
        hint->setText("Проверка сети будет повторена.");
        if (disconnecting)
            restore();
        return;
    }
    setAdapters(r.adapters);
    actual = r.configured;
    if (disconnecting) {
        restore();
        return;
    }
    if (!policy.wanted) {
        if (clockMs() >= nextRestore &&
            (!state.adapters.empty() || state.global || !state.doh.empty())) {
            nextRestore = clockMs() + 30000;
            perform("restore",
                    [this](Work &out, const Cancel &) { out.status = engine.restore(); });
        }
        return;
    }
    bool previousDue =
        clockMs() >= nextRestore &&
        std::any_of(state.adapters.begin(), state.adapters.end(), [&](const auto &b) {
            return b.applied && guidKey(b.guid) != guidKey(state.guid) &&
                   std::any_of(adapters.begin(), adapters.end(),
                               [&](const auto &a) { return guidKey(a.guid) == guidKey(b.guid); });
        });
    if (previousDue) {
        nextRestore = clockMs() + 30000;
        perform("previous", [this](Work &, const Cancel &) { engine.restorePrevious(); });
        return;
    }
    auto decision = policy.evaluate(adapters, r.configured, clockMs());
    updateUi();
    switch (decision.action) {
    case AutoAction::WaitingNetwork:
        setStatus("Ожидаю восстановления сети.");
        break;
    case AutoAction::WaitingStable:
        hint->setText("Ожидаю готовности сети или следующей попытки подключения.");
        break;
    case AutoAction::Connect:
        connectSelected(true, decision.adapter);
        break;
    case AutoAction::Health: {
        auto p = policy.settings;
        perform("health", [this, p](Work &out, const Cancel &token) {
            auto f = findProfile(p.profile);
            if (!f)
                throw Error("Неизвестный выбранный DNS");
            Profile fixed = *f;
            auto ip = p.preferred.value(f->name, state.server);
            if (f->contains(ip))
                fixed.addresses = {ip};
            auto result = probe.check(fixed, network.supportsDoh(), false, "chatgpt.com", token,
                                      clockMs() + 8000);
            out.healthy = result.dnsOk;
            if (!result.dnsOk)
                out.status = "Выбранный DNS не отвечает. Повторю подключение к нему. Для смены "
                             "нажми «Подобрать и подключить».";
        });
        break;
    }
    default:
        break;
    }
}
void Window::minimizeToTray() {
    if (preview)
        return;
    hide();
}
void Window::openWindow() {
    showNormal();
    raise();
    activateWindow();
}
void Window::exitApp() {
    if (busy || polling || disconnecting) {
        openWindow();
        setStatus("Дождись завершения операции.");
        return;
    }
    exiting = true;
    tray.hide();
    close();
    if (!qApp->property("selfTest").toBool())
        QCoreApplication::quit();
}
void Window::closeEvent(QCloseEvent *e) {
    if (!exiting && !preview) {
        e->ignore();
        minimizeToTray();
        return;
    }
    timer.stop();
    if (cancel)
        cancel->store(true);
    e->accept();
}
void Window::changeEvent(QEvent *e) {
    QWidget::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange && isMinimized() && !preview && !exiting)
        QTimer::singleShot(0, this, [this]() { minimizeToTray(); });
}
void Window::screenshots(const QString &result) {
    if (!preview || !loaded || !idle())
        throw Error("Просмотр ещё не готов");
    auto base = QFileInfo(result).absolutePath() + "/" + QFileInfo(result).completeBaseName();
    bool original = preferences.dark;
    auto shot = [&](const QString &suffix) {
        qApp->processEvents();
        if (!grab().save(base + suffix + ".png"))
            throw Error("Не удалось сохранить снимок интерфейса");
    };
    showPage(false);
    shot("");
    showPage(true);
    shot("-settings");
    showSection(true);
    shot("-options");
    darkTheme->setChecked(!original);
    showPage(false);
    shot("-theme");
    showPage(true);
    shot("-theme-settings");
    showSection(true);
    shot("-theme-options");
    darkTheme->setChecked(original);
    resize(minimumSize());
    showPage(false);
    shot("-small");
    showPage(true);
    shot("-small-settings");
    Storage::write(result, {{"Ok", !initialFailed},
                            {"Title", windowTitle()},
                            {"Profiles", static_cast<int>(profiles().size())},
                            {"Adapters", static_cast<int>(adapters.size())},
                            {"SelectionMode", "ButtonOnly"},
                            {"Preview", true},
                            {"Font", dotFamily},
                            {"Qt", qVersion()},
                            {"Status", status->toPlainText()}});
}
} // namespace murik
