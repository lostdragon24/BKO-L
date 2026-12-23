#ifndef CONTAINERRACKWIDGET_H
#define CONTAINERRACKWIDGET_H

#include <QHash>
#include <QListWidget>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

QT_BEGIN_NAMESPACE
class QComboBox;
class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;
class QEvent;
class QLabel;
class QListWidgetItem;
class QMimeData;
class QMouseEvent;
class QPaintEvent;
class QPushButton;
class QScrollArea;
class QSlider;
class QSpinBox;
QT_END_NAMESPACE

/** Сторона стойки: фасад (спереди) или тыл (сзади). */
enum class RackSide {
    Front,
    Rear
};

/** Ориентация оборудования на выбранной стороне стойки. */
enum class RackMountOrientation {
    Horizontal,     // занимает юниты по всей ширине
    VerticalLeft,   // вертикальный блок на левой направляющей
    VerticalRight   // вертикальный блок на правой направляющей
};

/**
 * Полотно визуальной схемы одной стороны серверной стойки/контейнера.
 *
 * Юниты нумеруются снизу вверх (1U - нижний), отображаются сверху вниз:
 * верхняя строка - максимальный юнит. Блок техники занимает height
 * последовательных юнитов начиная с start (нижний юнит).
 *
 * На странице одновременно показываются два полотна: фасад и тыл. На
 * каждом полотне блоки своей стороны рисуются обычным цветом, а блоки
 * противоположной стороны — серыми пунктирными тенями (ghost), чтобы
 * было видно, что юниты физически заняты. Горизонтальные блоки одной
 * стороны не пересекаются по юнитам; вертикальные блоки размещаются в
 * узкой полосе у левой/правой направляющей и могут сосуществовать с
 * горизонтальными на тех же юнитах. Глубокое оборудование (сервер) нельзя
 * разместить на тех же юнитах с другой стороны, а неглубокие аксессуары
 * (PDU/блок розеток, держатель кабеля) — можно.
 */
class RackCanvas : public QWidget
{
    Q_OBJECT

public:
    struct Block {
        QString id;
        QString label;
        QString tooltip;
        QString category;
        int start = 1;   // нижний юнит, 1..units
        int height = 1;  // высота в U
        RackMountOrientation mount = RackMountOrientation::Horizontal;
        bool ghost = false; // блок противоположной стороны (только показ)
        // Физические габариты и способ монтажа (для нестандартного
        // оборудования: DIN-рейка, узкие блоки и т.п.). 0 = не задано.
        int widthMm = 0;
        int heightMm = 0;
        int depthMm = 0;
        int offsetMm = 0;   // смещение по ширине от левой направляющей, мм
        QString mountType;
    };

    explicit RackCanvas(QWidget *parent = nullptr);

    void setRack(int units, const QVector<Block> &blocks);
    void setViewSide(RackSide side);
    RackSide viewSide() const { return m_viewSide; }
    void setSelectedEquipment(const QString &id);
    QString selectedEquipment() const { return m_selectedId; }
    int units() const { return m_units; }
    QVector<Block> blocks() const { return m_blocks; }
    /** Единый масштаб сетки: пикселей на миллиметр (ширина и высота
     *  масштабируются одинаково, пропорции шкафа сохраняются). */
    void setVisualScale(double pxPerMm);
    double visualScale() const { return m_pxPerMm; }

    /** Юнит (1..units) под точкой или 0 вне сетки. */
    int unitAt(const QPoint &point) const;
    /** id техники под точкой или пустая строка. */
    QString equipmentAt(const QPoint &point) const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void equipmentClicked(const QString &equipmentId);
    void unitClicked(int unit);
    void equipmentActivated(const QString &equipmentId);
    void equipmentDropped(const QString &equipmentId, int unit);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QRect blockRect(const Block &block) const;
    void updateCanvasSize();
    int rowHeight() const;
    int marginLeft() const { return 22; }
    int marginRight() const { return 4; }
    int marginTop() const { return 3; }
    int marginBottom() const { return 3; }
    int railWidth() const { return 12; }
    int unitFromY(int y) const;

    int m_units = 42;
    QVector<Block> m_blocks;
    QString m_selectedId;
    RackSide m_viewSide = RackSide::Front;
    int m_dropUnit = 0;
    double m_pxPerMm = 0.32;
};

/** Список техники с поддержкой перетаскивания в стойку. */
class RackEquipmentList : public QListWidget
{
    Q_OBJECT

public:
    explicit RackEquipmentList(QWidget *parent = nullptr);

protected:
    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QList<QListWidgetItem *> &items) const override;
};

/**
 * Страница контейнера/серверной стойки правой панели.
 *
 * Показывается при выборе в дереве узла container вместо страницы-заглушки.
 * В центре — единое графическое поле с двумя полотнами Фасад и Тыл
 * (видны одновременно), справа — прикреплённый к краю формы список
 * техники, ещё не размещённой в стойке; там же под списком — компактная
 * панель размещения: юнит, высота, сторона (спереди/сзади), монтаж
 * (горизонтально, вертикально слева/справа) и действия.
 *
 * На полотне противоположной стороны размещённая техника показывается
 * серой пунктирной тенью. Глубокую технику нельзя поставить на те же
 * юниты с другой стороны, а неглубокий аксессуар (PDU/блок розеток,
 * держатель кабеля, Прочее оборудование) — можно.
 *
 * Раскладка хранится в app_config (ключ rack_layout:<id контейнера>) в JSON,
 * без изменения схемы БД. Высота стойки берётся из containers.height в U;
 * устаревшие значения > 100 трактуются как миллиметры и переводятся в U.
 */
class ContainerRackWidget : public QWidget
{
    Q_OBJECT

public:
    struct EquipmentEntry {
        QString id;
        QString displayName;
        QString model;
        QString inventoryNumber;
        QString serialNumber;
        QString typeName;
        QString category;
        QString status;
        QString alias;
        QString purpose;
        QString notes;
        int widthMm = 0;
        int heightMm = 0;
        int depthMm = 0;
        QString mountType;
    };

    struct Placement {
        int start = 1;   // нижний юнит, 1..rackHeight
        int height = 1;  // высота в U
        RackSide side = RackSide::Front;
        RackMountOrientation mount = RackMountOrientation::Horizontal;
        int offsetMm = 0; // смещение по ширине для узкого/DIN оборудования
        int end() const { return start + height - 1; }
    };

    explicit ContainerRackWidget(QWidget *parent = nullptr);

    void setContainerId(const QString &containerId);
    QString containerId() const { return m_containerId; }

    /** Полная перечитка контейнера, техники и раскладки. */
    void refresh();

    /** Высота стойки в U: >100 трактуется как мм (44.45 мм на U), 0 -> 42. */
    static int rackHeightFor(const QString &type, int storedHeight);
    /** Ключ app_config для раскладки контейнера (<= 64 символов). */
    static QString layoutConfigKey(const QString &containerId);

    int rackHeight() const { return m_rackHeight; }
    QString containerName() const { return m_containerName; }
    QString containerType() const { return m_containerType; }
    const QVector<EquipmentEntry> &equipment() const { return m_equipment; }
    QHash<QString, Placement> placements() const { return m_placements; }
    QStringList placedEquipmentIds() const;
    QString selectedEquipmentId() const { return m_selectedId; }
    void selectEquipment(const QString &equipmentId);

    /** Текущая сторона для размещения по умолчанию (фасад или тыл). */
    void setViewSide(RackSide side);
    RackSide viewSide() const { return m_viewSide; }

    /** Разместить/переместить технику на фасаде горизонтально
     *  (совместимый вариант по умолчанию) и сохранить раскладку. */
    bool placeEquipment(const QString &equipmentId, int startU, int heightU,
                        QString *errorOut = nullptr);
    /** Разместить/переместить технику с выбором стороны и монтажа. */
    bool placeEquipment(const QString &equipmentId, int startU, int heightU,
                        RackSide side, RackMountOrientation mount,
                        QString *errorOut = nullptr);
    /** То же, но с горизонтальным смещением (мм) для узкого/DIN
     *  оборудования, чтобы несколько устройств могли стоять рядом. */
    bool placeEquipment(const QString &equipmentId, int startU, int heightU,
                        RackSide side, RackMountOrientation mount,
                        int offsetMm, QString *errorOut = nullptr);
    /** Снять технику с юнитов и сохранить раскладку. */
    bool removeEquipment(const QString &equipmentId);

signals:
    void openEquipmentRequested(const QString &equipmentId);
    void layoutChanged(const QString &containerId);
    void editContainerRequested(const QString &containerId);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onPlaceClicked();
    void onRemoveClicked();
    void onOpenClicked();
    void onCanvasEquipmentClicked(const QString &equipmentId);
    void onCanvasUnitClicked(int unit);
    void onCanvasEquipmentActivated(const QString &equipmentId);
    void onCanvasEquipmentDropped(const QString &equipmentId, int unit);
    void onListSelectionChanged();

private:
    void setupUi();
    void clearUi();
    bool loadContainer();
    void loadEquipment();
    void loadLayout();
    bool saveLayout(QString *errorOut = nullptr);
    static bool isShallowAccessory(const EquipmentEntry &entry);
    bool placementsConflict(const QString &idA, const Placement &a,
                            const QString &idB, const Placement &b) const;
    bool hasOverlap(const Placement &candidate, const QString &exceptId,
                    QString *conflictName = nullptr) const;
    const EquipmentEntry *entryById(const QString &equipmentId) const;
    bool isPlaced(const QString &equipmentId) const;
    void rebuildCanvas();
    void applyVisualScale(double pxPerMm);
    void fitScaleToViewport();
    void populateUnplacedList();
    void updateDetails();
    void updateInfo();
    void updateButtons();
    void syncPlacementControls();
    void setSelected(const QString &equipmentId, bool fromCanvas);
    static QString typeTitle(const QString &type);
    static QString sideTitle(RackSide side);
    static QString mountTitle(RackMountOrientation mount);

    QString m_containerId;
    QString m_containerName;
    QString m_containerType;
    QString m_containerLocation;
    QString m_containerModel;
    QString m_containerSerial;
    QString m_containerInventory;
    int m_storedHeight = 0;
    int m_rackHeight = 42;

    QVector<EquipmentEntry> m_equipment;
    QHash<QString, Placement> m_placements;
    QString m_selectedId;
    RackSide m_viewSide = RackSide::Front;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_headerLabel = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QLabel *m_detailLabel = nullptr;
    QLabel *m_unplacedEmptyLabel = nullptr;
    QPushButton *m_refreshButton = nullptr;
    QPushButton *m_editButton = nullptr;
    QPushButton *m_placeButton = nullptr;
    QPushButton *m_removeButton = nullptr;
    QPushButton *m_openButton = nullptr;
    QComboBox *m_sideCombo = nullptr;
    QComboBox *m_orientationCombo = nullptr;
    QSpinBox *m_startSpin = nullptr;
    QSpinBox *m_heightSpin = nullptr;
    QSpinBox *m_offsetSpin = nullptr;
    QSlider *m_scaleSlider = nullptr;
    QLabel *m_scaleValueLabel = nullptr;
    QLabel *m_scaleInfoLabel = nullptr;
    QPushButton *m_scaleFitButton = nullptr;
    double m_scalePxPerMm = 0.32;
    bool m_autoScale = true;
    bool m_applyingScale = false;
    bool m_scaleFitPending = false;
    QScrollArea *m_scrollArea = nullptr;
    RackCanvas *m_frontCanvas = nullptr;
    RackCanvas *m_rearCanvas = nullptr;
    RackEquipmentList *m_unplacedList = nullptr;
};

#endif // CONTAINERRACKWIDGET_H
