#include "containerrackwidget.h"

#include "database/databasemanager.h"
#include "database/db_utils.h"
#include "database/dbquery.h"

#include <QCryptographicHash>
#include <QComboBox>
#include <QDebug>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

const char kRackMime[] = "application/x-bko-equipment-id";

// Ширина полезной части 19" стойки (между направляющими), мм, полная
// ширина 19" (482,6 мм) и высота 1U.
constexpr int kRackInnerWidthMm = 450;
constexpr double kRackOuterWidthMm = 482.6;
constexpr double kUnitHeightMm = 44.45;

// Пределы масштаба схемы: пикселей на миллиметр.
constexpr double kMinPxPerMm = 0.08;
constexpr double kMaxPxPerMm = 1.60;
constexpr double kDefaultPxPerMm = 0.32;



QColor blockFillColor(const QString &category)
{
    const QString cat = category.trimmed().toLower();
    if (cat == QLatin1String("pc"))       return QColor(QStringLiteral("#dbeafe"));
    if (cat == QLatin1String("server"))   return QColor(QStringLiteral("#ede9fe"));
    if (cat == QLatin1String("network"))  return QColor(QStringLiteral("#ccfbf1"));
    if (cat == QLatin1String("printer"))  return QColor(QStringLiteral("#ffedd5"));
    if (cat == QLatin1String("ups"))      return QColor(QStringLiteral("#dcfce7"));
    if (cat == QLatin1String("pdu") || cat == QLatin1String("power")
        || cat == QLatin1String("power_strip")
        || cat == QLatin1String("power-strip")
        || cat == QLatin1String("power strip")
        || cat == QLatin1String("powerstrip")
        || cat == QLatin1String("cable_panel")
        || cat == QLatin1String("cable_holder")
        || cat == QLatin1String("cable-holder")
        || cat == QLatin1String("cable holder")
        || cat == QLatin1String("cableholder")
        || cat == QLatin1String("cable_manager")
        || cat == QLatin1String("cable-manager")
        || cat == QLatin1String("cable_organizer")
        || cat == QLatin1String("cable-organizer"))
        return QColor(QStringLiteral("#fef3c7"));
    if (cat == QLatin1String("monitor"))  return QColor(QStringLiteral("#e0e7ff"));
    if (cat == QLatin1String("scaner") || cat == QLatin1String("scanner"))
        return QColor(QStringLiteral("#fae8ff"));
    return QColor(QStringLiteral("#e5e7eb"));
}

QColor blockBorderColor(const QString &category)
{
    const QString cat = category.trimmed().toLower();
    if (cat == QLatin1String("pc"))       return QColor(QStringLiteral("#2563eb"));
    if (cat == QLatin1String("server"))   return QColor(QStringLiteral("#7c3aed"));
    if (cat == QLatin1String("network"))  return QColor(QStringLiteral("#0d9488"));
    if (cat == QLatin1String("printer"))  return QColor(QStringLiteral("#ea580c"));
    if (cat == QLatin1String("ups"))      return QColor(QStringLiteral("#16a34a"));
    if (cat == QLatin1String("pdu") || cat == QLatin1String("power")
        || cat == QLatin1String("power_strip")
        || cat == QLatin1String("power-strip")
        || cat == QLatin1String("power strip")
        || cat == QLatin1String("powerstrip")
        || cat == QLatin1String("cable_panel")
        || cat == QLatin1String("cable_holder")
        || cat == QLatin1String("cable-holder")
        || cat == QLatin1String("cable holder")
        || cat == QLatin1String("cableholder")
        || cat == QLatin1String("cable_manager")
        || cat == QLatin1String("cable-manager")
        || cat == QLatin1String("cable_organizer")
        || cat == QLatin1String("cable-organizer"))
        return QColor(QStringLiteral("#b45309"));
    if (cat == QLatin1String("monitor"))  return QColor(QStringLiteral("#4f46e5"));
    if (cat == QLatin1String("scaner") || cat == QLatin1String("scanner"))
        return QColor(QStringLiteral("#c026d3"));
    return QColor(QStringLiteral("#4b5563"));
}

QString statusDisplay(const QString &status)
{
    if (status == QLatin1String("working")) return QStringLiteral("В работе");
    if (status == QLatin1String("repair")) return QStringLiteral("В ремонте");
    if (status == QLatin1String("storage")) return QStringLiteral("На складе");
    if (status == QLatin1String("broken")) return QStringLiteral("Неисправно");
    if (status == QLatin1String("written_off")) return QStringLiteral("Списано");
    return status;
}

QString sideKey(RackSide side)
{
    return side == RackSide::Rear ? QStringLiteral("rear")
                                  : QStringLiteral("front");
}

RackSide sideFromKey(const QString &key)
{
    const QString value = key.trimmed().toLower();
    if (value == QLatin1String("rear") || value == QLatin1String("back")
        || value == QLatin1String("тыл") || value == QLatin1String("сзади"))
        return RackSide::Rear;
    return RackSide::Front;
}

QString mountKey(RackMountOrientation mount)
{
    if (mount == RackMountOrientation::VerticalLeft)
        return QStringLiteral("vertical_left");
    if (mount == RackMountOrientation::VerticalRight)
        return QStringLiteral("vertical_right");
    return QStringLiteral("horizontal");
}

RackMountOrientation mountFromKey(const QString &key)
{
    const QString value = key.trimmed().toLower();
    if (value == QLatin1String("vertical_left")
        || value == QLatin1String("vertical-left")
        || value == QLatin1String("vertical"))
        return RackMountOrientation::VerticalLeft;
    if (value == QLatin1String("vertical_right")
        || value == QLatin1String("vertical-right"))
        return RackMountOrientation::VerticalRight;
    return RackMountOrientation::Horizontal;
}

/** Эффективная ширина оборудования в шкафу, мм. Незаданная или
 *  стандартная 19" ширина считается полной (450 мм); узкие устройства
 *  (DIN-рейка и т.п.) занимают только часть ширины. */
int effectiveEquipmentWidthMm(const ContainerRackWidget::EquipmentEntry &entry)
{
    if (entry.widthMm > 0 && entry.widthMm < kRackInnerWidthMm)
        return qBound(1, entry.widthMm, kRackInnerWidthMm);
    return kRackInnerWidthMm;
}

bool isNarrowEquipment(const ContainerRackWidget::EquipmentEntry &entry)
{
    return entry.widthMm > 0 && entry.widthMm < kRackInnerWidthMm;
}

/** Рекомендуемая высота размещения в U по физической высоте, мм
 *  (1U = 44,45 мм, округление вверх). */
int suggestedEquipmentHeightU(const ContainerRackWidget::EquipmentEntry &entry)
{
    if (entry.heightMm <= 0)
        return 1;
    return qMax(1, static_cast<int>(
        std::ceil(static_cast<double>(entry.heightMm) / kUnitHeightMm)));
}

QString mountTypeTitle(const QString &key)
{
    const QString value = key.trimmed().toLower();
    if (value.isEmpty())
        return QString();
    if (value == QLatin1String("rack19") || value == QLatin1String("rack")
        || value == QLatin1String("19") || value == QLatin1String("стойка")) {
        return QStringLiteral("19\" стойка");
    }
    if (value == QLatin1String("din") || value == QLatin1String("din_rail")
        || value == QLatin1String("din-rail")
        || value == QLatin1String("дин") || value == QLatin1String("дин-рейка")) {
        return QStringLiteral("DIN-рейка");
    }
    if (value == QLatin1String("shelf") || value == QLatin1String("полка"))
        return QStringLiteral("полка");
    if (value == QLatin1String("vertical")
        || value == QLatin1String("вертикально"))
        return QStringLiteral("вертикально");
    if (value == QLatin1String("other") || value == QLatin1String("прочее"))
        return QStringLiteral("прочее");
    return key.trimmed();
}

QString dimensionsText(const ContainerRackWidget::EquipmentEntry &entry)
{
    QStringList parts;
    if (entry.widthMm > 0)
        parts << QStringLiteral("Ш %1").arg(entry.widthMm);
    if (entry.heightMm > 0)
        parts << QStringLiteral("В %1").arg(entry.heightMm);
    if (entry.depthMm > 0)
        parts << QStringLiteral("Г %1").arg(entry.depthMm);
    if (parts.isEmpty())
        return QString();
    return parts.join(QStringLiteral(" × ")) + QStringLiteral(" мм");
}

} // namespace

// ---------------------------------------------------------------------------
// RackCanvas
// ---------------------------------------------------------------------------
RackCanvas::RackCanvas(QWidget *parent)
    : QWidget(parent)
{
    setAcceptDrops(true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFocusPolicy(Qt::ClickFocus);
    updateCanvasSize();
    setToolTip(QStringLiteral(
        "Схема юнитов стойки: фасад и тыл одновременно. Серые пунктирные <br>"
        "блоки — техника с противоположной стороны. Перетащите технику из <br>"
        "списка справа или выберите её и укажите юнит на нужной стороне. <br>"
        "Двойной клик по блоку открывает карточку."));
}

void RackCanvas::setRack(int units, const QVector<Block> &blocks)
{
    m_units = qBound(1, units, 999);
    m_blocks = blocks;
    updateCanvasSize();
    update();
}

void RackCanvas::setVisualScale(double pxPerMm)
{
    const double scale = qBound(kMinPxPerMm, pxPerMm, kMaxPxPerMm);
    if (qFuzzyCompare(m_pxPerMm, scale))
        return;
    m_pxPerMm = scale;
    updateCanvasSize();
    update();
}

void RackCanvas::updateCanvasSize()
{
    const int gridW = qMax(40, qRound(kRackOuterWidthMm * m_pxPerMm));
    const int gridH = m_units * rowHeight();
    setFixedSize(marginLeft() + gridW + marginRight(),
                 marginTop() + gridH + marginBottom());
}

void RackCanvas::setViewSide(RackSide side)
{
    if (m_viewSide == side)
        return;
    m_viewSide = side;
    update();
}

void RackCanvas::setSelectedEquipment(const QString &id)
{
    if (m_selectedId == id)
        return;
    m_selectedId = id;
    update();
}

QSize RackCanvas::sizeHint() const
{
    return size();
}

QSize RackCanvas::minimumSizeHint() const
{
    return size();
}

int RackCanvas::rowHeight() const
{
    // Высота юнита в пикселях определяется единым масштабом px/мм:
    // ширина и высота шкафа масштабируются одинаково, поэтому схема
    // 42U-стойки остаётся вытянутой, а не превращается в кубик.
    return qMax(2, qRound(kUnitHeightMm * m_pxPerMm));
}

int RackCanvas::unitFromY(int y) const
{
    const int top = marginTop();
    const int gridHeight = m_units * rowHeight();
    if (y < top || y >= top + gridHeight)
        return 0;
    const int row = (y - top) / rowHeight();
    if (row < 0 || row >= m_units)
        return 0;
    return m_units - row; // верхняя строка - самый старший юнит
}

int RackCanvas::unitAt(const QPoint &point) const
{
    return unitFromY(point.y());
}

QString RackCanvas::equipmentAt(const QPoint &point) const
{
    // Вертикальные блоки рисуются поверх горизонтальных, поэтому и
    // попадание курсора сначала проверяем по ним.
    for (int i = m_blocks.size() - 1; i >= 0; --i) {
        const Block &block = m_blocks.at(i);
        if (!block.ghost && block.mount != RackMountOrientation::Horizontal
            && blockRect(block).contains(point))
            return block.id;
    }
    for (int i = m_blocks.size() - 1; i >= 0; --i) {
        const Block &block = m_blocks.at(i);
        if (!block.ghost && block.mount == RackMountOrientation::Horizontal
            && blockRect(block).contains(point))
            return block.id;
    }
    return QString();
}

QRect RackCanvas::blockRect(const Block &block) const
{
    const int height = qMax(1, block.height);
    const int start = qMax(1, block.start);
    const int topUnit = qMin(m_units, start + height - 1);
    const int bottomUnit = qMin(m_units, qMax(1, start));
    const int topRow = m_units - topUnit;
    const int span = qMax(1, topUnit - bottomUnit + 1);
    const int gridWidth = qMax(20, width() - marginLeft() - marginRight());
    const int rh = rowHeight();
    const int gridTop = marginTop();
    const int gridBottom = gridTop + m_units * rh;
    const int y = gridTop + topRow * rh + 1;
    const int h = qMax(4, span * rh - 2);

    if (block.mount != RackMountOrientation::Horizontal) {
        const int x = (block.mount == RackMountOrientation::VerticalLeft)
            ? marginLeft() + 1
            : marginLeft() + gridWidth - railWidth() + 1;
        return QRect(x, y, qMax(6, railWidth() - 2), h);
    }

    // Горизонтальное оборудование всегда занимает всю полезную ширину
    // шкафа: вертикальные блоки (например, батарейные модули на тыльной
    // стороне) рисуются поверх и «проходят сквозь» него, не сдвигая и не
    // сужая горизонтальные блоки.
    const int innerLeft = marginLeft() + 2;
    const int innerRight = marginLeft() + gridWidth - 2;
    const int innerWidth = qMax(8, innerRight - innerLeft);

    const bool narrow = block.widthMm > 0
                        && block.widthMm < kRackInnerWidthMm;
    int x = innerLeft;
    int w = innerWidth;
    if (narrow) {
        const int widthMm = qBound(1, block.widthMm, kRackInnerWidthMm);
        const int maxOffset = qMax(0, kRackInnerWidthMm - widthMm);
        const int offsetMm = qBound(0, block.offsetMm, maxOffset);
        w = qBound(8,
                   qRound(static_cast<double>(widthMm) / kRackInnerWidthMm
                          * innerWidth),
                   innerWidth);
        x = innerLeft + qRound(static_cast<double>(offsetMm)
                               / kRackInnerWidthMm * innerWidth);
        if (x + w > innerRight)
            x = innerRight - w;
        x = qMax(innerLeft, x);
    }

    // Узкое/DIN оборудование рисуем пропорционально физической высоте,
    // а не на все отведённые юниты: так виден реальный размер устройства.
    if (narrow && block.heightMm > 0) {
        const int bottomRow = m_units - qMax(1, start) + 1;
        const int bottomY = gridTop + bottomRow * rh;
        int physH = qMax(4, qRound(static_cast<double>(block.heightMm)
                                   / kUnitHeightMm * rh) - 2);
        physH = qMin(physH, qMax(4, gridBottom - gridTop - 2));
        int physY = bottomY - physH - 1;
        if (physY < gridTop + 1) {
            physY = gridTop + 1;
            physH = qMax(4, bottomY - 1 - physY);
        }
        if (physY + physH > gridBottom - 1)
            physH = qMax(4, gridBottom - 1 - physY);
        return QRect(x, physY, w, physH);
    }
    return QRect(x, y, w, h);
}

void RackCanvas::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const bool rear = (m_viewSide == RackSide::Rear);
    painter.fillRect(rect(), rear ? QColor(QStringLiteral("#f5f3ff"))
                                  : QColor(QStringLiteral("#f8fafc")));

    const int left = marginLeft();
    const int top = marginTop();
    const int gridWidth = qMax(20, width() - marginLeft() - marginRight());
    const int gridHeight = m_units * rowHeight();
    const QRect gridRect(left, top, gridWidth, gridHeight);

    // Корпус стойки (тыл слегка отличается оттенком рамки)
    painter.setPen(QPen(rear ? QColor(QStringLiteral("#6d28d9"))
                             : QColor(QStringLiteral("#334155")), 1));
    painter.setBrush(QColor(QStringLiteral("#ffffff")));
    painter.drawRoundedRect(gridRect.adjusted(-2, -2, 2, 2), 2, 2);

    // Строки юнитов и нумерация
    QFont unitFont = font();
    unitFont.setPointSize(6);
    painter.setFont(unitFont);
    for (int row = 0; row < m_units; ++row) {
        const int unit = m_units - row;
        const QRect rowRect(left, top + row * rowHeight(), gridWidth, rowHeight());
        painter.fillRect(rowRect,
                         (row % 2 == 0)
                             ? QColor(QStringLiteral("#ffffff"))
                             : (rear ? QColor(QStringLiteral("#f7f5ff"))
                                     : QColor(QStringLiteral("#f6f8fb"))));
        painter.setPen(QPen(QColor(QStringLiteral("#d7dde5")), 1));
        painter.drawLine(rowRect.topLeft(), rowRect.topRight());
        painter.setPen(QColor(QStringLiteral("#64748b")));
        painter.drawText(QRect(2, rowRect.top(), left - 6, rowHeight()),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(unit));
    }
    painter.setPen(QPen(QColor(QStringLiteral("#94a3b8")), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(gridRect.adjusted(0, 0, -1, -1));

    // Подсветка юнита при перетаскивании
    if (m_dropUnit >= 1 && m_dropUnit <= m_units) {
        const int row = m_units - m_dropUnit;
        const QRect dropRect(left + 1, top + row * rowHeight() + 1,
                             gridWidth - 1, rowHeight() - 1);
        painter.fillRect(dropRect, QColor(37, 99, 235, 32));
        painter.setPen(QPen(QColor(QStringLiteral("#2563eb")), 1, Qt::DashLine));
        painter.drawRect(dropRect);
    }

    // Блоки техники: сначала тени противоположной стороны, затем обычные
    // блоки, затем пунктирные контуры теней поверх — чтобы занятость была
    // видна даже при совмещении PDU с сервером на тех же юнитах.
    QFont blockFont = font();
    blockFont.setBold(true);
    blockFont.setPointSize(7);
    QFont ghostFont = blockFont;
    ghostFont.setBold(false);
    ghostFont.setItalic(true);

    auto drawBlock = [&](const Block &block, bool ghost) {
        const QRect rect = blockRect(block);
        const bool selected = !ghost && !m_selectedId.isEmpty()
                              && block.id == m_selectedId;
        QColor fill = blockFillColor(block.category);
        QColor border = blockBorderColor(block.category);
        if (ghost) {
            fill.setAlpha(55);
            border = QColor(QStringLiteral("#94a3b8"));
        }
        painter.setPen(QPen(selected ? QColor(QStringLiteral("#f59e0b")) : border,
                            selected ? 2.0 : 1.0,
                            ghost ? Qt::DashLine : Qt::SolidLine));
        painter.setBrush(fill);
        painter.drawRoundedRect(rect, 2, 2);

        if (block.mount == RackMountOrientation::Horizontal) {
            // Узкие блоки (DIN-рейка, небольшие модули): подпись вдоль
            // блока, иначе в 15–30 px ширины текст не читается.
            if (rect.width() < 90 && rect.height() >= 18) {
                QFont narrowFont = font();
                narrowFont.setBold(!ghost);
                narrowFont.setItalic(ghost);
                narrowFont.setPointSize(6);
                painter.setFont(narrowFont);
                painter.setPen(ghost ? QColor(QStringLiteral("#64748b"))
                                     : QColor(QStringLiteral("#111827")));
                painter.save();
                painter.translate(rect.center());
                painter.rotate(-90);
                const QRectF rotatedRect(-rect.height() / 2.0 + 1,
                                         -rect.width() / 2.0,
                                         rect.height() - 2.0, rect.width());
                const QString label = QFontMetrics(narrowFont).elidedText(
                    block.label, Qt::ElideRight, int(rotatedRect.width()));
                painter.drawText(rotatedRect, Qt::AlignCenter, label);
                painter.restore();
                return;
            }
            painter.setFont(ghost ? ghostFont : blockFont);
            painter.setPen(ghost ? QColor(QStringLiteral("#64748b"))
                                 : QColor(QStringLiteral("#111827")));
            const QRect textRect = rect.adjusted(4, 0, -4, 0);
            const QString label = QFontMetrics(ghost ? ghostFont : blockFont)
                                      .elidedText(block.label, Qt::ElideRight,
                                                  textRect.width());
            painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, label);
            if (!ghost && rect.height() >= rowHeight() * 2 - 2
                && textRect.width() > 100) {
                QFont smallFont = font();
                smallFont.setPointSize(6);
                painter.setFont(smallFont);
                painter.setPen(QColor(QStringLiteral("#374151")));
                const QString range = (block.height <= 1)
                    ? QStringLiteral("U%1").arg(block.start)
                    : QStringLiteral("U%1–U%2").arg(block.start)
                          .arg(block.start + block.height - 1);
                painter.drawText(rect.adjusted(4, 0, -4, -1),
                                 Qt::AlignRight | Qt::AlignBottom, range);
            }
        } else if (rect.height() >= rowHeight() * 2) {
            // Вертикальный блок: подпись повёрнута вдоль направляющей.
            QFont verticalFont = font();
            verticalFont.setBold(!ghost);
            verticalFont.setItalic(ghost);
            verticalFont.setPointSize(6);
            painter.setFont(verticalFont);
            painter.setPen(ghost ? QColor(QStringLiteral("#64748b"))
                                 : QColor(QStringLiteral("#111827")));
            painter.save();
            painter.translate(rect.center());
            painter.rotate(-90);
            const QRectF rotatedRect(-rect.height() / 2.0 + 1,
                                     -rect.width() / 2.0,
                                     rect.height() - 2.0, rect.width());
            const QString label = QFontMetrics(verticalFont).elidedText(
                block.label, Qt::ElideRight, int(rotatedRect.width()));
            painter.drawText(rotatedRect, Qt::AlignCenter, label);
            painter.restore();
        }
    };

    // Порядок отрисовки: сначала горизонтальные блоки (тени, затем
    // обычные), затем вертикальные (тени, затем обычные). Вертикальные
    // блоки на направляющих рисуются поверх горизонтальных и проходят
    // сквозь них, не сдвигая их по ширине.
    for (const Block &block : m_blocks) {
        if (block.ghost && block.mount == RackMountOrientation::Horizontal)
            drawBlock(block, true);
    }
    for (const Block &block : m_blocks) {
        if (!block.ghost && block.mount == RackMountOrientation::Horizontal)
            drawBlock(block, false);
    }
    for (const Block &block : m_blocks) {
        if (block.ghost && block.mount != RackMountOrientation::Horizontal)
            drawBlock(block, true);
    }
    for (const Block &block : m_blocks) {
        if (!block.ghost && block.mount != RackMountOrientation::Horizontal)
            drawBlock(block, false);
    }

    // Контуры теней и метка стороны (Ф — спереди, Т — сзади) поверх
    // обычных блоков, чтобы было видно совмещение на одних юнитах.
    QFont tagFont = font();
    tagFont.setPointSize(6);
    tagFont.setBold(true);
    for (const Block &block : m_blocks) {
        if (!block.ghost)
            continue;
        const QRect rect = blockRect(block);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(QStringLiteral("#94a3b8")), 1, Qt::DashLine));
        painter.drawRoundedRect(rect, 2, 2);
        if (rect.width() >= 18 && rect.height() >= rowHeight()) {
            const QString tag = (m_viewSide == RackSide::Rear)
                ? QStringLiteral("Ф") : QStringLiteral("Т");
            const QRect tagRect(rect.right() - 13, rect.top() + 1,
                                12, qMin(rect.height() - 2, rowHeight() - 2));
            painter.fillRect(tagRect, QColor(255, 255, 255, 225));
            painter.setFont(tagFont);
            painter.setPen(QColor(QStringLiteral("#64748b")));
            painter.drawText(tagRect, Qt::AlignCenter, tag);
        }
    }

    if (m_blocks.isEmpty()) {
        QFont emptyFont = font();
        emptyFont.setPointSize(8);
        painter.setFont(emptyFont);
        painter.setPen(QColor(QStringLiteral("#94a3b8")));
        painter.drawText(QRect(left, top + 4, gridWidth, 20),
                         Qt::AlignCenter,
                         rear ? QStringLiteral("Тыл пуст — разместите оборудование")
                              : QStringLiteral("Фасад пуст — разместите технику"));
    }
}

void RackCanvas::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    const QPoint pos = event->position().toPoint();
    const QString id = equipmentAt(pos);
    if (!id.isEmpty()) {
        m_selectedId = id;
        update();
        emit equipmentClicked(id);
        return;
    }
    const int unit = unitAt(pos);
    if (unit > 0) {
        emit unitClicked(unit);
        return;
    }
    QWidget::mousePressEvent(event);
}

void RackCanvas::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        const QString id = equipmentAt(event->position().toPoint());
        if (!id.isEmpty()) {
            emit equipmentActivated(id);
            return;
        }
    }
    QWidget::mouseDoubleClickEvent(event);
}

void RackCanvas::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasFormat(kRackMime)) {
        event->acceptProposedAction();
        return;
    }
    event->ignore();
}

void RackCanvas::dragMoveEvent(QDragMoveEvent *event)
{
    if (!event->mimeData() || !event->mimeData()->hasFormat(kRackMime)) {
        event->ignore();
        return;
    }
    const int y = qBound(marginTop(),
                         event->position().toPoint().y(),
                         marginTop() + m_units * rowHeight() - 1);
    const int unit = unitFromY(y);
    if (unit != m_dropUnit) {
        m_dropUnit = unit;
        update();
    }
    event->acceptProposedAction();
}

void RackCanvas::dragLeaveEvent(QDragLeaveEvent *event)
{
    Q_UNUSED(event);
    if (m_dropUnit != 0) {
        m_dropUnit = 0;
        update();
    }
}

void RackCanvas::dropEvent(QDropEvent *event)
{
    const int dropUnit = m_dropUnit;
    m_dropUnit = 0;
    update();
    if (!event->mimeData() || !event->mimeData()->hasFormat(kRackMime)) {
        event->ignore();
        return;
    }
    const QString id = QString::fromUtf8(
        event->mimeData()->data(kRackMime)).trimmed();
    int unit = unitAt(event->position().toPoint());
    if (unit <= 0)
        unit = dropUnit;
    if (id.isEmpty() || unit <= 0) {
        event->ignore();
        return;
    }
    emit equipmentDropped(id, unit);
    event->acceptProposedAction();
}

// ---------------------------------------------------------------------------
// RackEquipmentList
// ---------------------------------------------------------------------------
RackEquipmentList::RackEquipmentList(QWidget *parent)
    : QListWidget(parent)
{
    setSelectionMode(QAbstractItemView::SingleSelection);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
    setAlternatingRowColors(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setTextElideMode(Qt::ElideRight);
    setMinimumHeight(110);
}

QStringList RackEquipmentList::mimeTypes() const
{
    return QStringList{ QString::fromLatin1(kRackMime) };
}

QMimeData *RackEquipmentList::mimeData(const QList<QListWidgetItem *> &items) const
{
    if (items.isEmpty() || !items.first())
        return nullptr;
    const QString id = items.first()->data(Qt::UserRole).toString();
    if (id.isEmpty())
        return nullptr;
    auto *mime = new QMimeData;
    mime->setData(QString::fromLatin1(kRackMime), id.toUtf8());
    return mime;
}

// ---------------------------------------------------------------------------
// ContainerRackWidget
// ---------------------------------------------------------------------------
ContainerRackWidget::ContainerRackWidget(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("containerRackPage"));
    setupUi();
    clearUi();
}

QString ContainerRackWidget::typeTitle(const QString &type)
{
    if (type == QLatin1String("server_rack"))
        return QStringLiteral("🗄️ Серверная стойка");
    if (type == QLatin1String("cabinet"))
        return QStringLiteral("🗃️ Шкаф");
    if (type == QLatin1String("ups"))
        return QStringLiteral("🔋 ИБП");
    if (type == QLatin1String("patch_panel"))
        return QStringLiteral("🔌 Патч-панель");
    if (type == QLatin1String("case"))
        return QStringLiteral("📦 Корпус");
    return QStringLiteral("📦 Контейнер");
}

int ContainerRackWidget::rackHeightFor(const QString &type, int storedHeight)
{
    Q_UNUSED(type);
    if (storedHeight > 100) {
        // Устаревшие данные в миллиметрах: 1U = 44,45 мм (19" стандарт).
        const int units = qRound(static_cast<double>(storedHeight) / 44.45);
        return qBound(1, units, 999);
    }
    if (storedHeight >= 1)
        return qBound(1, storedHeight, 999);
    // По умолчанию стандартная стойка 42U.
    return 42;
}

QString ContainerRackWidget::layoutConfigKey(const QString &containerId)
{
    QString key = QStringLiteral("rack_layout:") + containerId;
    if (key.toUtf8().size() > 64) {
        const QByteArray digest = QCryptographicHash::hash(
            containerId.toUtf8(), QCryptographicHash::Sha1).toHex();
        key = QStringLiteral("rack_layout:") + QString::fromLatin1(digest);
    }
    return key;
}

QString ContainerRackWidget::sideTitle(RackSide side)
{
    return side == RackSide::Rear ? QStringLiteral("сзади")
                                  : QStringLiteral("спереди");
}

QString ContainerRackWidget::mountTitle(RackMountOrientation mount)
{
    if (mount == RackMountOrientation::VerticalLeft)
        return QStringLiteral("вертикально слева");
    if (mount == RackMountOrientation::VerticalRight)
        return QStringLiteral("вертикально справа");
    return QStringLiteral("горизонтально");
}

void ContainerRackWidget::setupUi()
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(4, 4, 4, 4);
    outer->setSpacing(2);

    // Страница занимает всю доступную форму: графическое поле с фасадом
    // и тылом слева, список оборудования и панель размещения справа.
    // Обе части растягиваются вместе с окном (без фиксированной ширины).
    auto *compact = new QWidget(this);
    compact->setObjectName(QStringLiteral("rackCompactContent"));
    compact->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    outer->addWidget(compact, 1);

    auto *root = new QVBoxLayout(compact);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(3);

    m_titleLabel = new QLabel(QStringLiteral("Контейнер"), compact);
    QFont titleFont = m_titleLabel->font();
    titleFont.setBold(true);
    titleFont.setPointSize(titleFont.pointSize() + 1);
    m_titleLabel->setFont(titleFont);

    const QString compactButtonStyle = QStringLiteral("padding: 0px 4px;");
    m_refreshButton = new QPushButton(QStringLiteral("🔄 Обновить"), compact);
    m_refreshButton->setObjectName(QStringLiteral("rackRefreshButton"));
    m_refreshButton->setToolTip(QStringLiteral("Перечитать состав контейнера и раскладку"));
    m_refreshButton->setMaximumHeight(22);
    m_refreshButton->setStyleSheet(compactButtonStyle);
    m_editButton = new QPushButton(QStringLiteral("✏ Контейнер"), compact);
    m_editButton->setObjectName(QStringLiteral("rackEditContainerButton"));
    m_editButton->setToolTip(QStringLiteral("Редактировать свойства контейнера (в т.ч. высоту в U)"));
    m_editButton->setMaximumHeight(22);
    m_editButton->setStyleSheet(compactButtonStyle);

    auto *header = new QHBoxLayout;
    header->setSpacing(4);
    header->addWidget(m_titleLabel);
    header->addStretch();
    header->addWidget(m_editButton);
    header->addWidget(m_refreshButton);
    root->addLayout(header);

    m_headerLabel = new QLabel(compact);
    m_headerLabel->setObjectName(QStringLiteral("rackHeaderLabel"));
    m_headerLabel->setStyleSheet(QStringLiteral("color: #555;"));
    m_headerLabel->setWordWrap(true);
    root->addWidget(m_headerLabel);

    m_summaryLabel = new QLabel(compact);
    m_summaryLabel->setObjectName(QStringLiteral("rackSummaryLabel"));
    QFont summaryFont = m_summaryLabel->font();
    summaryFont.setBold(true);
    m_summaryLabel->setFont(summaryFont);
    root->addWidget(m_summaryLabel);

    auto *content = new QHBoxLayout;
    content->setSpacing(6);

    // Левая часть: единое графическое поле Фасад | Тыл.
    auto *viewsPane = new QWidget(compact);
    viewsPane->setObjectName(QStringLiteral("rackViewsPane"));
    auto *viewsPaneLayout = new QVBoxLayout(viewsPane);
    viewsPaneLayout->setContentsMargins(0, 0, 0, 0);
    viewsPaneLayout->setSpacing(4);

    auto *viewsFrame = new QFrame(viewsPane);
    viewsFrame->setObjectName(QStringLiteral("rackViewsFrame"));
    viewsFrame->setFrameShape(QFrame::StyledPanel);
    viewsFrame->setMinimumWidth(300);
    viewsFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    viewsFrame->setStyleSheet(QStringLiteral(
        "QFrame#rackViewsFrame { background: #ffffff; border: 1px solid #cbd5e1;"
        " border-radius: 4px; }"));
    auto *viewsFrameLayout = new QHBoxLayout(viewsFrame);
    viewsFrameLayout->setContentsMargins(4, 4, 4, 4);
    viewsFrameLayout->setSpacing(6);

    auto makeRackColumn = [&](const QString &title, const QString &hint,
                              RackSide side, const QString &canvasName) {
        auto *column = new QWidget(viewsFrame);
        column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        auto *columnLayout = new QVBoxLayout(column);
        columnLayout->setContentsMargins(0, 0, 0, 0);
        columnLayout->setSpacing(1);
        auto *titleLabel = new QLabel(title, column);
        titleLabel->setAlignment(Qt::AlignCenter);
        titleLabel->setStyleSheet(QStringLiteral(
            "font-weight: 600; color: #334155;"));
        columnLayout->addWidget(titleLabel);
        auto *hintLabel = new QLabel(hint, column);
        hintLabel->setAlignment(Qt::AlignCenter);
        hintLabel->setStyleSheet(QStringLiteral(
            "color: #94a3b8; font-size: 8px;"));
        columnLayout->addWidget(hintLabel);
        auto *canvas = new RackCanvas(column);
        canvas->setObjectName(canvasName);
        canvas->setViewSide(side);
        canvas->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        columnLayout->addWidget(canvas, 1, Qt::AlignHCenter | Qt::AlignTop);
        return canvas;
    };
    m_frontCanvas = makeRackColumn(
        QStringLiteral("Фасад"),
        QStringLiteral("вид спереди"),
        RackSide::Front,
        QStringLiteral("rackFrontCanvas"));
    m_rearCanvas = makeRackColumn(
        QStringLiteral("Тыл"),
        QStringLiteral("серые блоки — с другой стороны"),
        RackSide::Rear,
        QStringLiteral("rackRearCanvas"));
    viewsFrameLayout->addWidget(m_frontCanvas->parentWidget(), 1);
    viewsFrameLayout->addWidget(m_rearCanvas->parentWidget(), 1);

    m_scrollArea = new QScrollArea(viewsPane);
    m_scrollArea->setObjectName(QStringLiteral("rackScrollArea"));
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scrollArea->setMinimumWidth(260);
    m_scrollArea->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_scrollArea->setWidget(viewsFrame);
    m_scrollArea->viewport()->installEventFilter(this);
    viewsPaneLayout->addWidget(m_scrollArea, 1);

    content->addWidget(viewsPane, 3);

    // Блок масштаба между схемой шкафа и списком оборудования. Схема
    // рисуется в едином масштабе px/мм по физическим габаритам стойки
    // (высота 1U = 44,45 мм, ширина 19" = 482,6 мм), поэтому при любом
    // растяжении формы пропорции 42U-шкафа сохраняются.
    auto *scalePane = new QFrame(compact);
    scalePane->setObjectName(QStringLiteral("rackScalePane"));
    scalePane->setFrameShape(QFrame::StyledPanel);
    scalePane->setMinimumWidth(88);
    scalePane->setMaximumWidth(104);
    scalePane->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    scalePane->setStyleSheet(QStringLiteral(
        "QFrame#rackScalePane { background: #ffffff; border: 1px solid #cbd5e1;"
        " border-radius: 4px; }"));
    auto *scaleLayout = new QVBoxLayout(scalePane);
    scaleLayout->setContentsMargins(4, 4, 4, 4);
    scaleLayout->setSpacing(3);

    auto *scaleTitle = new QLabel(QStringLiteral("Масштаб"), scalePane);
    scaleTitle->setAlignment(Qt::AlignCenter);
    scaleTitle->setStyleSheet(QStringLiteral("font-weight: 600; color: #334155;"));
    scaleLayout->addWidget(scaleTitle);

    m_scaleSlider = new QSlider(Qt::Vertical, scalePane);
    m_scaleSlider->setObjectName(QStringLiteral("rackScaleSlider"));
    m_scaleSlider->setRange(int(kMinPxPerMm * 100.0), int(kMaxPxPerMm * 100.0));
    m_scaleSlider->setValue(int(kDefaultPxPerMm * 100.0));
    m_scaleSlider->setTickPosition(QSlider::TicksBothSides);
    m_scaleSlider->setTickInterval(20);
    m_scaleSlider->setMinimumHeight(80);
    m_scaleSlider->setToolTip(QStringLiteral(
        "Масштаб схемы: пикселей на миллиметр. Ширина и высота шкафа "
        "масштабируются одинаково — пропорции сохраняются."));
    scaleLayout->addWidget(m_scaleSlider, 1, Qt::AlignHCenter);

    m_scaleValueLabel = new QLabel(scalePane);
    m_scaleValueLabel->setObjectName(QStringLiteral("rackScaleValueLabel"));
    m_scaleValueLabel->setAlignment(Qt::AlignCenter);
    m_scaleValueLabel->setStyleSheet(QStringLiteral(
        "color: #1e293b; font-size: 9px;"));
    scaleLayout->addWidget(m_scaleValueLabel);

    m_scaleInfoLabel = new QLabel(scalePane);
    m_scaleInfoLabel->setObjectName(QStringLiteral("rackScaleInfoLabel"));
    m_scaleInfoLabel->setAlignment(Qt::AlignCenter);
    m_scaleInfoLabel->setWordWrap(true);
    m_scaleInfoLabel->setStyleSheet(QStringLiteral(
        "color: #64748b; font-size: 8px;"));
    scaleLayout->addWidget(m_scaleInfoLabel);

    auto *zoomRow = new QHBoxLayout;
    zoomRow->setSpacing(2);
    auto *zoomOut = new QPushButton(QStringLiteral("−"), scalePane);
    zoomOut->setObjectName(QStringLiteral("rackScaleMinusButton"));
    zoomOut->setToolTip(QStringLiteral("Уменьшить масштаб"));
    zoomOut->setFixedWidth(24);
    zoomOut->setMaximumHeight(20);
    zoomOut->setStyleSheet(compactButtonStyle);
    auto *zoomIn = new QPushButton(QStringLiteral("+"), scalePane);
    zoomIn->setObjectName(QStringLiteral("rackScalePlusButton"));
    zoomIn->setToolTip(QStringLiteral("Увеличить масштаб"));
    zoomIn->setFixedWidth(24);
    zoomIn->setMaximumHeight(20);
    zoomIn->setStyleSheet(compactButtonStyle);
    zoomRow->addWidget(zoomOut);
    zoomRow->addWidget(zoomIn);
    scaleLayout->addLayout(zoomRow);

    m_scaleFitButton = new QPushButton(QStringLiteral("⤢ По размеру"), scalePane);
    m_scaleFitButton->setObjectName(QStringLiteral("rackScaleFitButton"));
    m_scaleFitButton->setToolTip(QStringLiteral(
        "Подобрать масштаб так, чтобы шкаф целиком помещался в области "
        "просмотра с сохранением пропорций"));
    m_scaleFitButton->setMaximumHeight(20);
    m_scaleFitButton->setStyleSheet(compactButtonStyle);
    scaleLayout->addWidget(m_scaleFitButton);

    content->addWidget(scalePane, 0);

    // Правая часть: список оборудования и блок Размещение вместе;
    // растягивается по ширине и высоте формы вместе с графическим полем.
    auto *side = new QWidget(compact);
    side->setObjectName(QStringLiteral("rackEquipmentPane"));
    side->setMinimumWidth(240);
    side->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *sideLayout = new QVBoxLayout(side);
    sideLayout->setContentsMargins(0, 0, 0, 0);
    sideLayout->setSpacing(3);

    auto *listGroup = new QGroupBox(QStringLiteral("Оборудование для размещения"), side);
    auto *listLayout = new QVBoxLayout(listGroup);
    listLayout->setContentsMargins(5, 4, 5, 4);
    listLayout->setSpacing(2);
    m_unplacedList = new RackEquipmentList(listGroup);
    m_unplacedList->setObjectName(QStringLiteral("rackEquipmentList"));
    m_unplacedList->setToolTip(QStringLiteral(
        "Техника контейнера, ещё не размещённая в стойке. <br>"
        "Перетащите её на фасад или тыл или выберите и нажмите <b>Разместить</b>."));
    listLayout->addWidget(m_unplacedList, 1);

    m_unplacedEmptyLabel = new QLabel(QStringLiteral("В контейнере нет техники."), listGroup);
    m_unplacedEmptyLabel->setObjectName(QStringLiteral("rackUnplacedEmptyLabel"));
    m_unplacedEmptyLabel->setWordWrap(true);
    m_unplacedEmptyLabel->setStyleSheet(QStringLiteral("color: #777;"));
    listLayout->addWidget(m_unplacedEmptyLabel);
    sideLayout->addWidget(listGroup, 1);

    auto *placementGroup = new QGroupBox(QStringLiteral("Размещение"), side);
    placementGroup->setObjectName(QStringLiteral("rackPlacementGroup"));
    auto *placementLayout = new QGridLayout(placementGroup);
    placementLayout->setContentsMargins(6, 4, 6, 4);
    placementLayout->setHorizontalSpacing(6);
    placementLayout->setVerticalSpacing(3);

    m_detailLabel = new QLabel(QStringLiteral("Техника не выбрана"), placementGroup);
    m_detailLabel->setObjectName(QStringLiteral("rackSelectedLabel"));
    m_detailLabel->setWordWrap(true);
    m_detailLabel->setTextFormat(Qt::RichText);
    m_detailLabel->setMinimumHeight(26);
    placementLayout->addWidget(m_detailLabel, 0, 0, 1, 2);

    m_startSpin = new QSpinBox(placementGroup);
    m_startSpin->setObjectName(QStringLiteral("rackStartSpin"));
    m_startSpin->setRange(1, 42);
    m_startSpin->setSuffix(QStringLiteral(" U"));
    m_startSpin->setMaximumHeight(22);
    m_startSpin->setToolTip(QStringLiteral("Нижний юнит размещения (нумерация снизу вверх)"));
    placementLayout->addWidget(new QLabel(QStringLiteral("Юнит:"), placementGroup), 1, 0);
    placementLayout->addWidget(m_startSpin, 1, 1);

    m_heightSpin = new QSpinBox(placementGroup);
    m_heightSpin->setObjectName(QStringLiteral("rackHeightSpin"));
    m_heightSpin->setRange(1, 42);
    m_heightSpin->setSuffix(QStringLiteral(" U"));
    m_heightSpin->setMaximumHeight(22);
    m_heightSpin->setToolTip(QStringLiteral(
        "Сколько юнитов занимает техника (для вертикального блока — длина по вертикали)"));
    placementLayout->addWidget(new QLabel(QStringLiteral("Высота:"), placementGroup), 2, 0);
    placementLayout->addWidget(m_heightSpin, 2, 1);

    m_offsetSpin = new QSpinBox(placementGroup);
    m_offsetSpin->setObjectName(QStringLiteral("rackOffsetSpin"));
    m_offsetSpin->setRange(0, kRackInnerWidthMm);
    m_offsetSpin->setSuffix(QStringLiteral(" мм"));
    m_offsetSpin->setMaximumHeight(22);
    m_offsetSpin->setToolTip(QStringLiteral(
        "Смещение от левой направляющей по ширине шкафа (для нестандартного "
        "оборудования: DIN-рейка, узкие блоки). Несколько устройств могут "
        "стоять рядом на одних юнитах."));
    placementLayout->addWidget(new QLabel(QStringLiteral("Смещение:"), placementGroup), 3, 0);
    placementLayout->addWidget(m_offsetSpin, 3, 1);

    m_sideCombo = new QComboBox(placementGroup);
    m_sideCombo->setObjectName(QStringLiteral("rackMountSideCombo"));
    m_sideCombo->addItem(QStringLiteral("Спереди"), static_cast<int>(RackSide::Front));
    m_sideCombo->addItem(QStringLiteral("Сзади"), static_cast<int>(RackSide::Rear));
    m_sideCombo->setMaximumHeight(22);
    m_sideCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_sideCombo->setToolTip(QStringLiteral(
        "Сторона стойки: фасад или тыл. На тыл поверх фронтальной техники "
        "можно ставить неглубокие аксессуары (PDU/блок розеток, держатель "
        "кабеля, прочее оборудование)."));
    placementLayout->addWidget(new QLabel(QStringLiteral("Сторона:"), placementGroup), 4, 0);
    placementLayout->addWidget(m_sideCombo, 4, 1);

    m_orientationCombo = new QComboBox(placementGroup);
    m_orientationCombo->setObjectName(QStringLiteral("rackOrientationCombo"));
    m_orientationCombo->addItem(QStringLiteral("Горизонтально"),
                                static_cast<int>(RackMountOrientation::Horizontal));
    m_orientationCombo->addItem(QStringLiteral("Вертикально ←"),
                                static_cast<int>(RackMountOrientation::VerticalLeft));
    m_orientationCombo->setItemData(
        m_orientationCombo->count() - 1,
        QStringLiteral("Вертикальный блок на левой направляющей"),
        Qt::ToolTipRole);
    m_orientationCombo->addItem(QStringLiteral("Вертикально →"),
                                static_cast<int>(RackMountOrientation::VerticalRight));
    m_orientationCombo->setItemData(
        m_orientationCombo->count() - 1,
        QStringLiteral("Вертикальный блок на правой направляющей"),
        Qt::ToolTipRole);
    m_orientationCombo->setMaximumHeight(22);
    m_orientationCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_orientationCombo->setToolTip(QStringLiteral(
        "Горизонтально — на юнитах по всей ширине; вертикально — вдоль "
        "левой или правой направляющей"));
    placementLayout->addWidget(new QLabel(QStringLiteral("Монтаж:"), placementGroup), 5, 0);
    placementLayout->addWidget(m_orientationCombo, 5, 1);

    m_placeButton = new QPushButton(QStringLiteral("📥 Разместить"), placementGroup);
    m_placeButton->setObjectName(QStringLiteral("rackPlaceButton"));
    m_placeButton->setToolTip(QStringLiteral("Разместить выбранную технику на выбранной стороне стойки"));
    m_placeButton->setMaximumHeight(22);
    m_placeButton->setStyleSheet(compactButtonStyle);
    placementLayout->addWidget(m_placeButton, 6, 0, 1, 2);

    auto *actionRow = new QHBoxLayout;
    actionRow->setSpacing(3);
    m_removeButton = new QPushButton(QStringLiteral("➖ Снять"), placementGroup);
    m_removeButton->setObjectName(QStringLiteral("rackRemoveButton"));
    m_removeButton->setToolTip(QStringLiteral("Снять выбранную технику с юнитов"));
    m_removeButton->setMaximumHeight(22);
    m_removeButton->setStyleSheet(compactButtonStyle);
    m_openButton = new QPushButton(QStringLiteral("📋 Карточка"), placementGroup);
    m_openButton->setObjectName(QStringLiteral("rackOpenButton"));
    m_openButton->setToolTip(QStringLiteral("Открыть карточку выбранной техники"));
    m_openButton->setMaximumHeight(22);
    m_openButton->setStyleSheet(compactButtonStyle);
    actionRow->addWidget(m_removeButton);
    actionRow->addWidget(m_openButton);
    placementLayout->addLayout(actionRow, 7, 0, 1, 2);

    placementLayout->setColumnStretch(1, 1);
    sideLayout->addWidget(placementGroup, 0);

    content->addWidget(side, 2);
    root->addLayout(content, 1);

    connect(m_refreshButton, &QPushButton::clicked, this, &ContainerRackWidget::refresh);
    connect(m_editButton, &QPushButton::clicked, this, [this]() {
        if (!m_containerId.isEmpty())
            emit editContainerRequested(m_containerId);
    });
    connect(m_placeButton, &QPushButton::clicked, this, &ContainerRackWidget::onPlaceClicked);
    connect(m_removeButton, &QPushButton::clicked, this, &ContainerRackWidget::onRemoveClicked);
    connect(m_openButton, &QPushButton::clicked, this, &ContainerRackWidget::onOpenClicked);
    connect(m_frontCanvas, &RackCanvas::equipmentClicked,
            this, &ContainerRackWidget::onCanvasEquipmentClicked);
    connect(m_rearCanvas, &RackCanvas::equipmentClicked,
            this, &ContainerRackWidget::onCanvasEquipmentClicked);
    connect(m_frontCanvas, &RackCanvas::unitClicked, this, [this](int unit) {
        setViewSide(RackSide::Front);
        onCanvasUnitClicked(unit);
    });
    connect(m_rearCanvas, &RackCanvas::unitClicked, this, [this](int unit) {
        setViewSide(RackSide::Rear);
        onCanvasUnitClicked(unit);
    });
    connect(m_frontCanvas, &RackCanvas::equipmentActivated,
            this, &ContainerRackWidget::onCanvasEquipmentActivated);
    connect(m_rearCanvas, &RackCanvas::equipmentActivated,
            this, &ContainerRackWidget::onCanvasEquipmentActivated);
    connect(m_frontCanvas, &RackCanvas::equipmentDropped, this,
            [this](const QString &id, int unit) {
        setViewSide(RackSide::Front);
        onCanvasEquipmentDropped(id, unit);
    });
    connect(m_rearCanvas, &RackCanvas::equipmentDropped, this,
            [this](const QString &id, int unit) {
        setViewSide(RackSide::Rear);
        onCanvasEquipmentDropped(id, unit);
    });
    connect(m_scaleSlider, &QSlider::valueChanged, this, [this](int value) {
        if (m_applyingScale)
            return;
        m_autoScale = false;
        applyVisualScale(value / 100.0);
    });
    connect(zoomOut, &QPushButton::clicked, this, [this]() {
        m_autoScale = false;
        if (m_scaleSlider)
            m_scaleSlider->setValue(m_scaleSlider->value() - 10);
    });
    connect(zoomIn, &QPushButton::clicked, this, [this]() {
        m_autoScale = false;
        if (m_scaleSlider)
            m_scaleSlider->setValue(m_scaleSlider->value() + 10);
    });
    connect(m_scaleFitButton, &QPushButton::clicked, this, [this]() {
        m_autoScale = true;
        fitScaleToViewport();
    });
    connect(m_unplacedList, &QListWidget::itemSelectionChanged,
            this, &ContainerRackWidget::onListSelectionChanged);
    connect(m_unplacedList, &QListWidget::itemDoubleClicked,
            this, [this](QListWidgetItem *item) {
        if (!item)
            return;
        const QString id = item->data(Qt::UserRole).toString();
        if (!id.isEmpty())
            emit openEquipmentRequested(id);
    });
}

void ContainerRackWidget::applyVisualScale(double pxPerMm)
{
    const double scale = qBound(kMinPxPerMm, pxPerMm, kMaxPxPerMm);
    m_scalePxPerMm = scale;

    m_applyingScale = true;
    if (m_scaleSlider) {
        QSignalBlocker blocker(m_scaleSlider);
        m_scaleSlider->setValue(qRound(scale * 100.0));
    }
    m_applyingScale = false;

    if (m_frontCanvas)
        m_frontCanvas->setVisualScale(scale);
    if (m_rearCanvas)
        m_rearCanvas->setVisualScale(scale);

    if (m_scaleValueLabel) {
        const int unitPx = qMax(2, qRound(kUnitHeightMm * scale));
        m_scaleValueLabel->setText(
            QStringLiteral("%1 px/мм\n1U = %2 px")
                .arg(scale, 0, 'f', 2).arg(unitPx));
    }
    if (m_scaleInfoLabel) {
        const int heightMm = qRound(m_rackHeight * kUnitHeightMm);
        const int widthMm = qRound(kRackOuterWidthMm);
        m_scaleInfoLabel->setText(
            QStringLiteral("%1U\n≈ %2 мм\n%3 × %4 мм")
                .arg(m_rackHeight).arg(heightMm).arg(widthMm).arg(heightMm));
        m_scaleInfoLabel->setToolTip(
            QStringLiteral("Физические габариты стойки: ширина 19\" (%1 мм), "
                           "высота %2U × 44,45 мм = %3 мм.\n"
                           "Схема рисуется в едином масштабе по ширине и высоте.")
                .arg(widthMm).arg(m_rackHeight).arg(heightMm));
    }
}

void ContainerRackWidget::fitScaleToViewport()
{
    if (!m_scrollArea)
        return;
    const QSize vp = m_scrollArea->viewport()->size();
    if (vp.width() < 80 || vp.height() < 80) {
        applyVisualScale(m_scalePxPerMm);
        return;
    }

    // Доступное место: ширина делится на два полотна (фасад и тыл) с
    // учётом их полей, высота — за вычетом заголовков колонок и рамки.
    const double availHeight = qMax(20.0, vp.height() - 46.0);
    const double availWidth = qMax(40.0, vp.width() - 68.0);
    const double byHeight = availHeight
                            / (qMax(1, m_rackHeight) * kUnitHeightMm);
    const double byWidth = availWidth / (2.0 * kRackOuterWidthMm);
    const double scale = qBound(kMinPxPerMm, qMin(byHeight, byWidth),
                                kMaxPxPerMm);
    applyVisualScale(scale);
}

bool ContainerRackWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (m_scrollArea && watched == m_scrollArea->viewport()
        && event->type() == QEvent::Resize) {
        if (m_autoScale && !m_scaleFitPending) {
            m_scaleFitPending = true;
            QTimer::singleShot(0, this, [this]() {
                m_scaleFitPending = false;
                if (m_autoScale)
                    fitScaleToViewport();
            });
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ContainerRackWidget::clearUi()
{
    m_containerName.clear();
    m_containerType.clear();
    m_containerLocation.clear();
    m_containerModel.clear();
    m_containerSerial.clear();
    m_containerInventory.clear();
    m_storedHeight = 0;
    m_rackHeight = 42;
    m_equipment.clear();
    m_placements.clear();
    m_selectedId.clear();
    m_viewSide = RackSide::Front;
    m_autoScale = true;

    if (m_titleLabel)
        m_titleLabel->setText(QStringLiteral("Контейнер"));
    if (m_headerLabel)
        m_headerLabel->clear();
    if (m_summaryLabel)
        m_summaryLabel->clear();
    if (m_detailLabel)
        m_detailLabel->setText(QStringLiteral("Техника не выбрана"));
    if (m_unplacedEmptyLabel)
        m_unplacedEmptyLabel->setText(QStringLiteral("В контейнере нет техники."));
    if (m_unplacedList) {
        QSignalBlocker blocker(m_unplacedList);
        m_unplacedList->clear();
    }
    if (m_startSpin) {
        QSignalBlocker blocker(m_startSpin);
        m_startSpin->setRange(1, 42);
        m_startSpin->setValue(1);
    }
    if (m_heightSpin) {
        QSignalBlocker blocker(m_heightSpin);
        m_heightSpin->setRange(1, 42);
        m_heightSpin->setValue(1);
    }
    if (m_offsetSpin) {
        QSignalBlocker blocker(m_offsetSpin);
        m_offsetSpin->setRange(0, kRackInnerWidthMm);
        m_offsetSpin->setValue(0);
    }
    if (m_sideCombo) {
        QSignalBlocker blocker(m_sideCombo);
        const int idx = m_sideCombo->findData(
            static_cast<int>(RackSide::Front));
        if (idx >= 0)
            m_sideCombo->setCurrentIndex(idx);
    }
    if (m_orientationCombo) {
        QSignalBlocker blocker(m_orientationCombo);
        const int idx = m_orientationCombo->findData(
            static_cast<int>(RackMountOrientation::Horizontal));
        if (idx >= 0)
            m_orientationCombo->setCurrentIndex(idx);
    }
    if (m_frontCanvas) {
        m_frontCanvas->setViewSide(RackSide::Front);
        m_frontCanvas->setRack(42, {});
        m_frontCanvas->setSelectedEquipment(QString());
    }
    if (m_rearCanvas) {
        m_rearCanvas->setViewSide(RackSide::Rear);
        m_rearCanvas->setRack(42, {});
        m_rearCanvas->setSelectedEquipment(QString());
    }
    applyVisualScale(kDefaultPxPerMm);
    updateButtons();
}

void ContainerRackWidget::setViewSide(RackSide side)
{
    m_viewSide = side;
    if (m_sideCombo) {
        QSignalBlocker blocker(m_sideCombo);
        const int idx = m_sideCombo->findData(static_cast<int>(side));
        if (idx >= 0)
            m_sideCombo->setCurrentIndex(idx);
    }
}

void ContainerRackWidget::syncPlacementControls()
{
    const bool placed = isPlaced(m_selectedId);
    const Placement p = placed ? m_placements.value(m_selectedId) : Placement{};
    if (m_sideCombo) {
        QSignalBlocker blocker(m_sideCombo);
        const int idx = m_sideCombo->findData(static_cast<int>(
            placed ? p.side : m_viewSide));
        if (idx >= 0)
            m_sideCombo->setCurrentIndex(idx);
    }
    if (m_orientationCombo) {
        QSignalBlocker blocker(m_orientationCombo);
        const int idx = m_orientationCombo->findData(static_cast<int>(
            placed ? p.mount : RackMountOrientation::Horizontal));
        if (idx >= 0)
            m_orientationCombo->setCurrentIndex(idx);
    }
    if (placed) {
        if (m_startSpin) {
            QSignalBlocker blocker(m_startSpin);
            m_startSpin->setValue(qBound(1, p.start, m_rackHeight));
        }
        if (m_heightSpin) {
            QSignalBlocker blocker(m_heightSpin);
            m_heightSpin->setValue(qBound(1, p.height, m_rackHeight));
        }
        if (m_offsetSpin) {
            QSignalBlocker blocker(m_offsetSpin);
            m_offsetSpin->setValue(qBound(0, p.offsetMm, kRackInnerWidthMm));
        }
    }
}

void ContainerRackWidget::setContainerId(const QString &containerId)
{
    if (m_containerId != containerId) {
        m_selectedId.clear();
        m_viewSide = RackSide::Front;
        m_autoScale = true;
    }
    m_containerId = containerId;
    refresh();
}

void ContainerRackWidget::refresh()
{
    if (m_containerId.isEmpty()) {
        clearUi();
        return;
    }
    if (!loadContainer()) {
        clearUi();
        return;
    }
    loadEquipment();
    loadLayout();

    if (!m_selectedId.isEmpty() && !entryById(m_selectedId))
        m_selectedId.clear();

    if (m_startSpin) {
        QSignalBlocker blocker(m_startSpin);
        m_startSpin->setRange(1, qMax(1, m_rackHeight));
    }
    if (m_heightSpin) {
        QSignalBlocker blocker(m_heightSpin);
        m_heightSpin->setRange(1, qMax(1, m_rackHeight));
    }
    if (m_offsetSpin) {
        QSignalBlocker blocker(m_offsetSpin);
        m_offsetSpin->setRange(0, kRackInnerWidthMm);
    }

    m_titleLabel->setText(QStringLiteral("%1: %2")
                              .arg(typeTitle(m_containerType),
                                   m_containerName.isEmpty() ? m_containerId
                                                             : m_containerName));

    QStringList headerParts;
    if (!m_containerLocation.isEmpty())
        headerParts << QStringLiteral("Локация: %1").arg(m_containerLocation);
    if (!m_containerModel.isEmpty())
        headerParts << QStringLiteral("Модель: %1").arg(m_containerModel);
    if (!m_containerSerial.isEmpty())
        headerParts << QStringLiteral("Серийный №: %1").arg(m_containerSerial);
    if (!m_containerInventory.isEmpty())
        headerParts << QStringLiteral("Инв. №: %1").arg(m_containerInventory);
    if (m_storedHeight > 100) {
        headerParts << QStringLiteral("Высота в БД: %1 мм ≈ %2U")
                           .arg(m_storedHeight).arg(m_rackHeight);
    }
    headerParts << QStringLiteral("Высота: %1U").arg(m_rackHeight);
    m_headerLabel->setText(headerParts.join(QStringLiteral("  ·  ")));

    if (m_selectedId.isEmpty()) {
        if (m_startSpin) {
            QSignalBlocker blocker(m_startSpin);
            m_startSpin->setValue(1);
        }
        if (m_heightSpin) {
            QSignalBlocker blocker(m_heightSpin);
            m_heightSpin->setValue(1);
        }
        if (m_offsetSpin) {
            QSignalBlocker blocker(m_offsetSpin);
            m_offsetSpin->setValue(0);
        }
    }
    syncPlacementControls();

    rebuildCanvas();
    applyVisualScale(m_scalePxPerMm);
    if (m_autoScale && m_scrollArea) {
        const QSize vp = m_scrollArea->viewport()->size();
        if (vp.width() >= 80 && vp.height() >= 80)
            fitScaleToViewport();
    }
    populateUnplacedList();
    updateDetails();
    updateInfo();
    updateButtons();
}

bool ContainerRackWidget::loadContainer()
{
    DbQuery q = dbu::select(
        QStringLiteral(
            "SELECT c.name, COALESCE(c.type, ''), COALESCE(c.model, ''), "
            "       COALESCE(c.location_id, ''), COALESCE(c.serial_number, ''), "
            "       COALESCE(c.inventory_number, ''), COALESCE(c.height, 0), "
            "       COALESCE(l.name, '') "
            "FROM containers c "
            "LEFT JOIN locations l ON l.id = c.location_id "
            "WHERE c.id = ?"),
        { m_containerId });
    if (!q.isActive() || !q.next()) {
        if (q.lastError().isValid())
            qWarning() << "ContainerRackWidget: не удалось загрузить контейнер:"
                       << q.lastError().text();
        return false;
    }
    m_containerName = q.value(0).toString();
    m_containerType = q.value(1).toString();
    m_containerModel = q.value(2).toString();
    m_containerLocation = q.value(7).toString();
    if (m_containerLocation.isEmpty())
        m_containerLocation = q.value(3).toString();
    m_containerSerial = q.value(4).toString();
    m_containerInventory = q.value(5).toString();
    m_storedHeight = q.value(6).toInt();
    m_rackHeight = rackHeightFor(m_containerType, m_storedHeight);
    return true;
}

void ContainerRackWidget::loadEquipment()
{
    m_equipment.clear();
    DbQuery q = dbu::select(
        QStringLiteral(
            "SELECT e.id, COALESCE(e.network_name, ''), COALESCE(e.model, ''), "
            "       COALESCE(e.inventory_number, ''), COALESCE(e.serial_number, ''), "
            "       COALESCE(t.name, ''), COALESCE(e.category, ''), "
            "       COALESCE(e.status, ''), COALESCE(e.alias, ''), "
            "       COALESCE(e.purpose, ''), COALESCE(e.notes, ''), "
            "       COALESCE(e.width_mm, 0), COALESCE(e.height_mm, 0), "
            "       COALESCE(e.depth_mm, 0), COALESCE(e.mount_type, '') "
            "FROM equipment e "
            "LEFT JOIN equipment_types t ON t.id = e.type_id "
            "WHERE e.container_id = ? "
            "ORDER BY e.network_name, e.inventory_number, e.model, e.id"),
        { m_containerId });
    if (!q.isActive()) {
        if (q.lastError().isValid())
            qWarning() << "ContainerRackWidget: не удалось загрузить технику:"
                       << q.lastError().text();
        return;
    }
    while (q.next()) {
        EquipmentEntry e;
        e.id = q.value(0).toString();
        const QString netName = q.value(1).toString().trimmed();
        e.model = q.value(2).toString().trimmed();
        e.inventoryNumber = q.value(3).toString().trimmed();
        e.serialNumber = q.value(4).toString().trimmed();
        e.typeName = q.value(5).toString().trimmed();
        e.category = q.value(6).toString().trimmed();
        e.status = q.value(7).toString().trimmed();
        e.alias = q.value(8).toString().trimmed();
        e.purpose = q.value(9).toString().trimmed();
        e.notes = q.value(10).toString().trimmed();
        e.widthMm = q.value(11).toInt();
        e.heightMm = q.value(12).toInt();
        e.depthMm = q.value(13).toInt();
        e.mountType = q.value(14).toString().trimmed();
        e.displayName = netName;
        if (e.displayName.isEmpty())
            e.displayName = e.inventoryNumber;
        if (e.displayName.isEmpty())
            e.displayName = e.model;
        if (e.displayName.isEmpty())
            e.displayName = e.typeName;
        if (e.displayName.isEmpty())
            e.displayName = e.id;
        m_equipment.append(e);
    }
}

void ContainerRackWidget::loadLayout()
{
    m_placements.clear();
    const QString raw = DatabaseManager::instance().configValue(
        layoutConfigKey(m_containerId), QString());
    if (raw.trimmed().isEmpty())
        return;

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        qWarning() << "ContainerRackWidget: некорректная раскладка стойки:"
                   << parseError.errorString();
        return;
    }
    const QJsonObject root = doc.object();
    const QJsonObject items = root.value(QStringLiteral("items")).isObject()
        ? root.value(QStringLiteral("items")).toObject()
        : root;

    QHash<QString, Placement> candidates;
    QStringList keys = items.keys();
    std::sort(keys.begin(), keys.end());
    for (const QString &id : keys) {
        if (!entryById(id))
            continue;
        const QJsonValue value = items.value(id);
        int start = 0;
        int height = 1;
        int offsetMm = 0;
        RackSide side = RackSide::Front;
        RackMountOrientation mount = RackMountOrientation::Horizontal;
        if (value.isObject()) {
            const QJsonObject obj = value.toObject();
            start = obj.value(QStringLiteral("start")).toInt(0);
            height = obj.value(QStringLiteral("height")).toInt(1);
            offsetMm = obj.value(QStringLiteral("offset_mm")).toInt(0);
            side = sideFromKey(obj.value(QStringLiteral("side")).toString(
                QStringLiteral("front")));
            if (obj.contains(QStringLiteral("orientation"))) {
                mount = mountFromKey(obj.value(
                    QStringLiteral("orientation")).toString());
            } else if (obj.contains(QStringLiteral("mount"))) {
                mount = mountFromKey(obj.value(
                    QStringLiteral("mount")).toString());
            }
        } else if (value.isArray()) {
            const QJsonArray arr = value.toArray();
            if (arr.size() >= 1)
                start = arr.at(0).toInt(0);
            if (arr.size() >= 2)
                height = arr.at(1).toInt(1);
        } else if (value.isDouble()) {
            start = value.toInt(0);
            height = 1;
        }
        if (start < 1)
            continue;
        height = qBound(1, height, m_rackHeight);
        if (start > m_rackHeight)
            start = m_rackHeight;
        if (start + height - 1 > m_rackHeight)
            start = m_rackHeight - height + 1;
        if (start < 1)
            start = 1;
        Placement p;
        p.start = start;
        p.height = height;
        p.side = side;
        p.mount = mount;
        if (const EquipmentEntry *entry = entryById(id)) {
            const int maxOffset = qMax(0, kRackInnerWidthMm
                                          - effectiveEquipmentWidthMm(*entry));
            p.offsetMm = qBound(0, offsetMm, maxOffset);
        }
        bool conflict = false;
        for (auto it = candidates.constBegin(); it != candidates.constEnd(); ++it) {
            if (placementsConflict(id, p, it.key(), it.value())) {
                conflict = true;
                break;
            }
        }
        if (conflict)
            continue;
        candidates.insert(id, p);
    }
    m_placements = candidates;
}

bool ContainerRackWidget::saveLayout(QString *errorOut)
{
    QJsonObject items;
    for (const EquipmentEntry &e : m_equipment) {
        if (!m_placements.contains(e.id))
            continue;
        const Placement p = m_placements.value(e.id);
        QJsonObject obj;
        obj.insert(QStringLiteral("start"), p.start);
        obj.insert(QStringLiteral("height"), p.height);
        obj.insert(QStringLiteral("side"), sideKey(p.side));
        obj.insert(QStringLiteral("orientation"), mountKey(p.mount));
        if (p.offsetMm > 0)
            obj.insert(QStringLiteral("offset_mm"), p.offsetMm);
        items.insert(e.id, obj);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 3);
    root.insert(QStringLiteral("items"), items);
    const QString json = QString::fromUtf8(
        QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!DatabaseManager::instance().setConfigValue(
            layoutConfigKey(m_containerId), json)) {
        if (errorOut)
            *errorOut = QStringLiteral("Не удалось сохранить раскладку стойки: %1")
                            .arg(DatabaseManager::instance().lastError());
        return false;
    }
    return true;
}

const ContainerRackWidget::EquipmentEntry *ContainerRackWidget::entryById(
    const QString &equipmentId) const
{
    if (equipmentId.isEmpty())
        return nullptr;
    for (const EquipmentEntry &e : m_equipment) {
        if (e.id == equipmentId)
            return &e;
    }
    return nullptr;
}

bool ContainerRackWidget::isPlaced(const QString &equipmentId) const
{
    return !equipmentId.isEmpty() && m_placements.contains(equipmentId);
}

QStringList ContainerRackWidget::placedEquipmentIds() const
{
    QStringList ids;
    for (const EquipmentEntry &e : m_equipment) {
        if (m_placements.contains(e.id))
            ids << e.id;
    }
    return ids;
}

bool ContainerRackWidget::isShallowAccessory(const EquipmentEntry &entry)
{
    const QString cat = entry.category.trimmed().toLower();
    const QStringList shallowCats = {
        QStringLiteral("pdu"),
        QStringLiteral("power"),
        QStringLiteral("power_strip"),
        QStringLiteral("power-strip"),
        QStringLiteral("power strip"),
        QStringLiteral("powerstrip"),
        QStringLiteral("cable_panel"),
        QStringLiteral("cable_holder"),
        QStringLiteral("cable-holder"),
        QStringLiteral("cable holder"),
        QStringLiteral("cableholder"),
        QStringLiteral("cable_manager"),
        QStringLiteral("cable-manager"),
        QStringLiteral("cable_organizer"),
        QStringLiteral("cable-organizer"),
        QStringLiteral("accesory"),
        QStringLiteral("accessory"),
        QStringLiteral("passive")
    };
    if (shallowCats.contains(cat))
        return true;

    // Явно указанная небольшая глубина: устройство физически не занимает
    // всю глубину шкафа (DIN-рейка, компактные блоки) и может делить
    // юниты с оборудованием на противоположной стороне.
    if (entry.depthMm > 0 && entry.depthMm <= 250)
        return true;

    // Явно глубокая категория не переопределяется названием/моделью.
    const QStringList deepCats = {
        QStringLiteral("pc"), QStringLiteral("server"),
        QStringLiteral("printer"), QStringLiteral("monitor"),
        QStringLiteral("network"), QStringLiteral("scanner"),
        QStringLiteral("scaner"), QStringLiteral("ups"),
        QStringLiteral("peripheral")
    };
    if (deepCats.contains(cat))
        return false;

    const QString type = entry.typeName.trimmed().toLower();
    const QStringList shallowWords = {
        QStringLiteral("pdu"),
        QStringLiteral("пду"),
        QStringLiteral("power strip"),
        QStringLiteral("powerstrip"),
        QStringLiteral("power distribution"),
        QStringLiteral("распределитель питания"),
        QStringLiteral("блок розет"),
        QStringLiteral("розеточн"),
        QStringLiteral("розеточный"),
        QStringLiteral("удлинитель"),
        QStringLiteral("сетевой фильтр"),
        QStringLiteral("фильтр питания"),
        QStringLiteral("пилот"),
        QStringLiteral("cable holder"),
        QStringLiteral("cable manager"),
        QStringLiteral("cable organizer"),
        QStringLiteral("cable management"),
        QStringLiteral("держатель кабел"),
        QStringLiteral("держател кабел"),
        QStringLiteral("держатель для кабел"),
        QStringLiteral("фиксатор кабел"),
        QStringLiteral("кабельный органайзер"),
        QStringLiteral("кабельный организатор"),
        QStringLiteral("кабельный держатель"),
        QStringLiteral("кабель-органайзер"),
        QStringLiteral("кабель-канал"),
        QStringLiteral("кабельный канал"),
        QStringLiteral("кабельный лоток"),
        QStringLiteral("кабельная планка"),
        QStringLiteral("кабельная полка"),
        QStringLiteral("кабельная стяжка"),
        QStringLiteral("организатор кабел"),
        QStringLiteral("органайзер для кабел"),
        QStringLiteral("органайзер кабельн"),
        QStringLiteral("органайзер кабел"),
        QStringLiteral("patch panel"),
        QStringLiteral("патч-панель"),
        QStringLiteral("патч панель"),
        QStringLiteral("полка"),
        QStringLiteral("планка"),
        QStringLiteral("brush"),
        QStringLiteral("щетка"),
        QStringLiteral("щётка"),
        QStringLiteral("лоток"),
        QStringLiteral("хомут"),
        QStringLiteral("стяжка")
    };
    auto containsAny = [&shallowWords](const QString &text) {
        if (text.isEmpty())
            return false;
        for (const QString &word : shallowWords) {
            if (text.contains(word))
                return true;
        }
        return false;
    };

    // Категория Прочее оборудование» (в т.ч. legacy-типы OT/CNT/USB/...)
    // не сообщает глубину. В стойке такие записи — аксессуары (PDU,
    // держатели кабеля, полки и т.п.), поэтому им разрешено делить U с
    // противоположной стороной. Явно глубокие категории отсечены выше.
    const bool genericCat = cat.isEmpty() || cat == QLatin1String("other");
    if (genericCat) {
        const QStringList deepTypes = {
            QStringLiteral("сервер"), QStringLiteral("server"),
            QStringLiteral("арм"), QStringLiteral("рабочая станция"),
            QStringLiteral("ноутбук"), QStringLiteral("принтер"),
            QStringLiteral("мфу"), QStringLiteral("копир"),
            QStringLiteral("сканер"), QStringLiteral("монитор"),
            QStringLiteral("коммутатор"), QStringLiteral("маршрутизатор"),
            QStringLiteral("ибп"), QStringLiteral("телефон"),
            QStringLiteral("факс")
        };
        for (const QString &word : deepTypes) {
            if (type == word || type.contains(word))
                return false;
        }
        return true;
    }

    // Неизвестная неглубокая категория: распознаём по типу, отображаемому
    // имени, псевдониму, назначению, модели и заметкам.
    const QStringList texts = {
        type,
        entry.displayName.trimmed().toLower(),
        entry.alias.trimmed().toLower(),
        entry.purpose.trimmed().toLower(),
        entry.model.trimmed().toLower(),
        entry.notes.trimmed().toLower()
    };
    for (const QString &text : texts) {
        if (containsAny(text))
            return true;
    }
    return false;
}

bool ContainerRackWidget::placementsConflict(const QString &idA,
                                             const Placement &a,
                                             const QString &idB,
                                             const Placement &b) const
{
    const bool overlap = a.start <= b.end() && b.start <= a.end();
    if (!overlap)
        return false;

    const bool aVertical = a.mount != RackMountOrientation::Horizontal;
    const bool bVertical = b.mount != RackMountOrientation::Horizontal;

    if (a.side != b.side) {
        // Разные стороны: глубокая техника не может занимать одни и те же
        // юниты. Исключение — неглубокий аксессуар на тыльной стороне
        // (PDU/блок розеток, держатель кабеля), который физически не
        // занимает всю глубину стойки и может делить U с фронтальной
        // техникой (в т.ч. вертикальный PDU на задней направляющей).
        const QString &rearId = (a.side == RackSide::Rear) ? idA : idB;
        const EquipmentEntry *rearEntry = entryById(rearId);
        if (rearEntry && isShallowAccessory(*rearEntry))
            return false;
        return true;
    }

    // Одна сторона: вертикальный блок сосуществует с горизонтальным на тех
    // же юнитах; два вертикальных блока конфликтуют только на одной
    // направляющей при пересечении юнитов.
    if (aVertical != bVertical)
        return false;
    if (aVertical) {
        if (a.mount != b.mount)
            return false;
        return true;
    }

    // Два горизонтальных блока на одной стороне: узкие устройства
    // (DIN-рейка и т.п.) могут стоять рядом на одних юнитах, если их
    // горизонтальные диапазоны (смещение + ширина) не пересекаются.
    const EquipmentEntry *entryA = entryById(idA);
    const EquipmentEntry *entryB = entryById(idB);
    const int widthA = entryA ? effectiveEquipmentWidthMm(*entryA)
                              : kRackInnerWidthMm;
    const int widthB = entryB ? effectiveEquipmentWidthMm(*entryB)
                              : kRackInnerWidthMm;
    const int offsetA = qBound(0, a.offsetMm,
                               qMax(0, kRackInnerWidthMm - widthA));
    const int offsetB = qBound(0, b.offsetMm,
                               qMax(0, kRackInnerWidthMm - widthB));
    return offsetA < offsetB + widthB && offsetB < offsetA + widthA;
}

bool ContainerRackWidget::hasOverlap(const Placement &candidate,
                                     const QString &exceptId,
                                     QString *conflictName) const
{
    for (auto it = m_placements.constBegin(); it != m_placements.constEnd(); ++it) {
        if (it.key() == exceptId)
            continue;
        if (placementsConflict(exceptId, candidate, it.key(), it.value())) {
            if (conflictName) {
                const EquipmentEntry *other = entryById(it.key());
                *conflictName = other ? other->displayName : it.key();
            }
            return true;
        }
    }
    return false;
}

bool ContainerRackWidget::placeEquipment(const QString &equipmentId, int startU,
                                         int heightU, QString *errorOut)
{
    return placeEquipment(equipmentId, startU, heightU, RackSide::Front,
                          RackMountOrientation::Horizontal, errorOut);
}

bool ContainerRackWidget::placeEquipment(const QString &equipmentId, int startU,
                                         int heightU, RackSide side,
                                         RackMountOrientation mount,
                                         QString *errorOut)
{
    return placeEquipment(equipmentId, startU, heightU, side, mount, 0, errorOut);
}

bool ContainerRackWidget::placeEquipment(const QString &equipmentId, int startU,
                                         int heightU, RackSide side,
                                         RackMountOrientation mount,
                                         int offsetMm, QString *errorOut)
{
    const auto fail = [errorOut](const QString &message) {
        if (errorOut)
            *errorOut = message;
        return false;
    };
    if (m_containerId.isEmpty())
        return fail(QStringLiteral("Контейнер не выбран."));
    const EquipmentEntry *entry = entryById(equipmentId);
    if (!entry)
        return fail(QStringLiteral("Техника не найдена в контейнере."));
    if (m_rackHeight < 1)
        return fail(QStringLiteral("Высота стойки не задана."));
    if (heightU < 1)
        return fail(QStringLiteral("Высота техники должна быть не меньше 1U."));
    if (heightU > m_rackHeight)
        return fail(QStringLiteral("Техника высотой %1U не помещается в стойку "
                                   "высотой %2U.")
                        .arg(heightU).arg(m_rackHeight));
    if (startU < 1 || startU > m_rackHeight)
        return fail(QStringLiteral("Нижний юнит должен быть от 1 до %1U.")
                        .arg(m_rackHeight));
    if (startU + heightU - 1 > m_rackHeight)
        return fail(QStringLiteral("Размещение U%1–U%2 выходит за пределы стойки "
                                   "высотой %3U.")
                        .arg(startU).arg(startU + heightU - 1).arg(m_rackHeight));

    const int equipWidthMm = effectiveEquipmentWidthMm(*entry);
    const int maxOffset = qMax(0, kRackInnerWidthMm - equipWidthMm);
    if (offsetMm < 0 || offsetMm > maxOffset) {
        if (equipWidthMm >= kRackInnerWidthMm)
            return fail(QStringLiteral("Оборудование занимает всю ширину шкафа — "
                                       "смещение должно быть 0 мм."));
        return fail(QStringLiteral("Смещение %1 мм выходит за пределы шкафа "
                                   "(допустимо 0–%2 мм при ширине %3 мм).")
                        .arg(offsetMm).arg(maxOffset).arg(equipWidthMm));
    }

    Placement candidate;
    candidate.start = startU;
    candidate.height = heightU;
    candidate.side = side;
    candidate.mount = mount;
    candidate.offsetMm = offsetMm;

    QString conflictName;
    if (hasOverlap(candidate, equipmentId, &conflictName)) {
        if (mount != RackMountOrientation::Horizontal)
            return fail(QStringLiteral("Юниты U%1–U%2 уже заняты: %3.")
                            .arg(startU).arg(startU + heightU - 1)
                            .arg(conflictName));
        return fail(QStringLiteral("Место U%1–U%2 (смещение %3 мм, ширина %4 мм) "
                                   "уже занято: %5.")
                        .arg(startU).arg(startU + heightU - 1)
                        .arg(offsetMm).arg(equipWidthMm).arg(conflictName));
    }

    const bool hadOld = m_placements.contains(equipmentId);
    const Placement old = m_placements.value(equipmentId);
    m_placements.insert(equipmentId, candidate);

    QString saveError;
    if (!saveLayout(&saveError)) {
        if (hadOld)
            m_placements.insert(equipmentId, old);
        else
            m_placements.remove(equipmentId);
        return fail(saveError);
    }
    m_selectedId = equipmentId;
    refresh();
    emit layoutChanged(m_containerId);
    return true;
}

bool ContainerRackWidget::removeEquipment(const QString &equipmentId)
{
    if (!m_placements.contains(equipmentId))
        return false;
    const Placement old = m_placements.value(equipmentId);
    m_placements.remove(equipmentId);
    QString saveError;
    if (!saveLayout(&saveError)) {
        m_placements.insert(equipmentId, old);
        qWarning() << "ContainerRackWidget:" << saveError;
        return false;
    }
    m_selectedId = equipmentId;
    refresh();
    emit layoutChanged(m_containerId);
    return true;
}

void ContainerRackWidget::selectEquipment(const QString &equipmentId)
{
    if (!equipmentId.isEmpty() && !entryById(equipmentId))
        return;
    const bool changed = (m_selectedId != equipmentId);
    m_selectedId = equipmentId;
    if (changed && !m_selectedId.isEmpty() && !isPlaced(m_selectedId)) {
        const EquipmentEntry *entry = entryById(m_selectedId);
        if (m_heightSpin) {
            QSignalBlocker blocker(m_heightSpin);
            m_heightSpin->setValue(entry ? suggestedEquipmentHeightU(*entry) : 1);
        }
        if (m_offsetSpin) {
            QSignalBlocker blocker(m_offsetSpin);
            m_offsetSpin->setValue(0);
        }
    }
    syncPlacementControls();

    if (m_unplacedList) {
        QSignalBlocker blocker(m_unplacedList);
        m_unplacedList->clearSelection();
        if (!m_selectedId.isEmpty() && !isPlaced(m_selectedId)) {
            for (int i = 0; i < m_unplacedList->count(); ++i) {
                QListWidgetItem *item = m_unplacedList->item(i);
                if (item && item->data(Qt::UserRole).toString() == m_selectedId) {
                    m_unplacedList->setCurrentItem(item);
                    item->setSelected(true);
                    break;
                }
            }
        }
    }
    const QString selectedPlaced = isPlaced(m_selectedId)
        ? m_selectedId : QString();
    if (m_frontCanvas)
        m_frontCanvas->setSelectedEquipment(selectedPlaced);
    if (m_rearCanvas)
        m_rearCanvas->setSelectedEquipment(selectedPlaced);
    updateDetails();
    updateButtons();
}

void ContainerRackWidget::setSelected(const QString &equipmentId, bool fromCanvas)
{
    Q_UNUSED(fromCanvas);
    selectEquipment(equipmentId);
}

void ContainerRackWidget::rebuildCanvas()
{
    QVector<RackCanvas::Block> frontBlocks;
    QVector<RackCanvas::Block> rearBlocks;
    for (const EquipmentEntry &e : m_equipment) {
        if (!m_placements.contains(e.id))
            continue;
        const Placement p = m_placements.value(e.id);
        RackCanvas::Block base;
        base.id = e.id;
        base.label = e.displayName;
        if (!e.model.isEmpty())
            base.label += QStringLiteral(" · ") + e.model;
        QStringList tooltip;
        tooltip << e.displayName;
        if (!e.typeName.isEmpty()) tooltip << QStringLiteral("Тип: %1").arg(e.typeName);
        if (!e.model.isEmpty()) tooltip << QStringLiteral("Модель: %1").arg(e.model);
        if (!e.serialNumber.isEmpty()) tooltip << QStringLiteral("Серийный №: %1").arg(e.serialNumber);
        if (!e.inventoryNumber.isEmpty()) tooltip << QStringLiteral("Инв. №: %1").arg(e.inventoryNumber);
        const QString status = statusDisplay(e.status);
        if (!status.isEmpty()) tooltip << QStringLiteral("Состояние: %1").arg(status);
        tooltip << QStringLiteral("Сторона: %1, %2")
                       .arg(sideTitle(p.side), mountTitle(p.mount));
        tooltip << (p.height <= 1
                        ? QStringLiteral("Юнит: %1U").arg(p.start)
                        : QStringLiteral("Юниты: %1U–%2U (высота %3U)")
                              .arg(p.start).arg(p.end()).arg(p.height));
        const QString dims = dimensionsText(e);
        if (!dims.isEmpty())
            tooltip << QStringLiteral("Габариты: %1").arg(dims);
        const QString mountType = mountTypeTitle(e.mountType);
        if (!mountType.isEmpty())
            tooltip << QStringLiteral("Монтаж: %1").arg(mountType);
        if (isNarrowEquipment(e))
            tooltip << QStringLiteral("Ширина в шкафу: %1 мм (смещение %2 мм)")
                           .arg(effectiveEquipmentWidthMm(e)).arg(p.offsetMm);
        base.tooltip = tooltip.join(QLatin1Char('\n'));
        base.category = e.category;
        base.start = p.start;
        base.height = p.height;
        base.mount = p.mount;
        base.widthMm = e.widthMm;
        base.heightMm = e.heightMm;
        base.depthMm = e.depthMm;
        base.offsetMm = p.offsetMm;
        base.mountType = e.mountType;

        RackCanvas::Block frontBlock = base;
        frontBlock.ghost = (p.side == RackSide::Rear);
        if (frontBlock.ghost) {
            frontBlock.tooltip += QStringLiteral(
                "\nНа тыльной стороне (показано серой тенью)");
        }
        frontBlocks.append(frontBlock);

        RackCanvas::Block rearBlock = base;
        rearBlock.ghost = (p.side == RackSide::Front);
        if (rearBlock.ghost) {
            rearBlock.tooltip += QStringLiteral(
                "\nНа фасадной стороне (показано серой тенью)");
        }
        rearBlocks.append(rearBlock);
    }

    const QString selectedPlaced = isPlaced(m_selectedId)
        ? m_selectedId : QString();
    if (m_frontCanvas) {
        m_frontCanvas->setViewSide(RackSide::Front);
        m_frontCanvas->setRack(m_rackHeight, frontBlocks);
        m_frontCanvas->setSelectedEquipment(selectedPlaced);
    }
    if (m_rearCanvas) {
        m_rearCanvas->setViewSide(RackSide::Rear);
        m_rearCanvas->setRack(m_rackHeight, rearBlocks);
        m_rearCanvas->setSelectedEquipment(selectedPlaced);
    }
}

void ContainerRackWidget::populateUnplacedList()
{
    if (!m_unplacedList)
        return;
    QSignalBlocker blocker(m_unplacedList);
    m_unplacedList->clear();
    int unplacedCount = 0;
    for (const EquipmentEntry &e : m_equipment) {
        if (m_placements.contains(e.id))
            continue;
        ++unplacedCount;
        QString text = e.displayName;
        if (!e.model.isEmpty())
            text += QStringLiteral(" — ") + e.model;
        if (!e.inventoryNumber.isEmpty())
            text += QStringLiteral(" [%1]").arg(e.inventoryNumber);
        const QString dims = dimensionsText(e);
        if (!dims.isEmpty())
            text += QStringLiteral(" (%1)").arg(dims);
        auto *item = new QListWidgetItem(text, m_unplacedList);
        item->setData(Qt::UserRole, e.id);
        QStringList tooltip;
        tooltip << e.displayName;
        if (!e.typeName.isEmpty()) tooltip << QStringLiteral("Тип: %1").arg(e.typeName);
        if (!e.model.isEmpty()) tooltip << QStringLiteral("Модель: %1").arg(e.model);
        if (!e.serialNumber.isEmpty()) tooltip << QStringLiteral("Серийный №: %1").arg(e.serialNumber);
        if (!e.inventoryNumber.isEmpty()) tooltip << QStringLiteral("Инв. №: %1").arg(e.inventoryNumber);
        if (!dims.isEmpty()) tooltip << QStringLiteral("Габариты: %1").arg(dims);
        const QString mountType = mountTypeTitle(e.mountType);
        if (!mountType.isEmpty()) tooltip << QStringLiteral("Монтаж: %1").arg(mountType);
        const QString status = statusDisplay(e.status);
        if (!status.isEmpty()) tooltip << QStringLiteral("Состояние: %1").arg(status);
        item->setToolTip(tooltip.join(QLatin1Char('\n')));
        if (e.id == m_selectedId) {
            m_unplacedList->setCurrentItem(item);
            item->setSelected(true);
        }
    }
    if (m_unplacedEmptyLabel) {
        if (m_equipment.isEmpty())
            m_unplacedEmptyLabel->setText(QStringLiteral("В контейнере нет техники."));
        else if (unplacedCount == 0)
            m_unplacedEmptyLabel->setText(
                QStringLiteral("Вся техника контейнера размещена в стойке."));
        else
            m_unplacedEmptyLabel->clear();
        m_unplacedEmptyLabel->setVisible(unplacedCount == 0);
    }
}

void ContainerRackWidget::updateDetails()
{
    if (!m_detailLabel)
        return;
    const EquipmentEntry *entry = entryById(m_selectedId);
    if (!entry) {
        m_detailLabel->setText(QStringLiteral("Техника не выбрана"));
        return;
    }
    QString html;
    html += QStringLiteral("<b>%1</b>").arg(entry->displayName.toHtmlEscaped());
    if (!entry->typeName.isEmpty())
        html += QStringLiteral("<br>Тип: %1").arg(entry->typeName.toHtmlEscaped());
    if (!entry->model.isEmpty())
        html += QStringLiteral("<br>Модель: %1").arg(entry->model.toHtmlEscaped());
    if (!entry->inventoryNumber.isEmpty())
        html += QStringLiteral("<br>Инв. №: %1").arg(entry->inventoryNumber.toHtmlEscaped());
    if (!entry->serialNumber.isEmpty())
        html += QStringLiteral("<br>Серийный №: %1").arg(entry->serialNumber.toHtmlEscaped());
    const QString dims = dimensionsText(*entry);
    if (!dims.isEmpty())
        html += QStringLiteral("<br>Габариты: %1").arg(dims.toHtmlEscaped());
    const QString mountType = mountTypeTitle(entry->mountType);
    if (!mountType.isEmpty())
        html += QStringLiteral("<br>Монтаж: %1").arg(mountType.toHtmlEscaped());
    if (m_placements.contains(entry->id)) {
        const Placement p = m_placements.value(entry->id);
        QString placementInfo;
        if (p.height <= 1)
            placementInfo = QStringLiteral("Занято: юнит %1U").arg(p.start);
        else
            placementInfo = QStringLiteral("Занято: U%1–U%2 (%3U)")
                                .arg(p.start).arg(p.end()).arg(p.height);
        placementInfo += QStringLiteral(", %1").arg(sideTitle(p.side));
        if (p.mount != RackMountOrientation::Horizontal)
            placementInfo += QStringLiteral(", %1").arg(mountTitle(p.mount));
        if (isNarrowEquipment(*entry))
            placementInfo += QStringLiteral(", ширина %1 мм, смещение %2 мм")
                                 .arg(effectiveEquipmentWidthMm(*entry))
                                 .arg(p.offsetMm);
        html += QStringLiteral("<br><i>%1</i>").arg(placementInfo);
    } else {
        html += QStringLiteral("<br><i>Не размещена в стойке</i>");
    }
    if (isShallowAccessory(*entry)) {
        html += QStringLiteral(
            "<br><i>Неглубокий аксессуар: можно делить U с противоположной стороной</i>");
    }
    m_detailLabel->setText(html);
}

void ContainerRackWidget::updateInfo()
{
    if (!m_summaryLabel)
        return;
    int frontCount = 0;
    int rearCount = 0;
    QVector<bool> frontUsed(m_rackHeight + 1, false);
    QVector<bool> rearUsed(m_rackHeight + 1, false);
    for (const EquipmentEntry &e : m_equipment) {
        if (!m_placements.contains(e.id))
            continue;
        const Placement p = m_placements.value(e.id);
        if (p.side == RackSide::Rear)
            ++rearCount;
        else
            ++frontCount;
        if (p.mount != RackMountOrientation::Horizontal)
            continue;
        QVector<bool> &used = (p.side == RackSide::Rear) ? rearUsed : frontUsed;
        for (int u = qMax(1, p.start);
             u <= qMin(m_rackHeight, p.end()); ++u)
            used[u] = true;
    }
    int frontOccupied = 0;
    int rearOccupied = 0;
    for (int u = 1; u <= m_rackHeight; ++u) {
        if (frontUsed.value(u)) ++frontOccupied;
        if (rearUsed.value(u)) ++rearOccupied;
    }
    const int frontFree = qMax(0, m_rackHeight - frontOccupied);
    const int rearFree = qMax(0, m_rackHeight - rearOccupied);
    m_summaryLabel->setText(
        QStringLiteral("Высота: %1U  ·  Спереди: %2  ·  Сзади: %3  ·  "
                       "Свободно: фасад %4U / тыл %5U")
            .arg(m_rackHeight).arg(frontCount).arg(rearCount)
            .arg(frontFree).arg(rearFree));
}

void ContainerRackWidget::updateButtons()
{
    const DatabaseManager &db = DatabaseManager::instance();
    const bool canEdit = db.isConnected()
        && db.hasPermission(QStringLiteral("equipment_edit"));
    const bool canEditContainer = db.isConnected()
        && (db.hasPermission(QStringLiteral("dictionaries_admin"))
            || db.hasPermission(QStringLiteral("equipment_edit")));
    const bool hasSelection = entryById(m_selectedId) != nullptr;
    const bool placed = hasSelection && isPlaced(m_selectedId);

    if (m_placeButton) {
        m_placeButton->setEnabled(canEdit && hasSelection);
        m_placeButton->setText(placed ? QStringLiteral("↕ Переместить")
                                      : QStringLiteral("📥 Разместить"));
    }
    if (m_removeButton)
        m_removeButton->setEnabled(canEdit && placed);
    if (m_openButton)
        m_openButton->setEnabled(hasSelection);
    if (m_editButton)
        m_editButton->setEnabled(canEditContainer && !m_containerId.isEmpty());
    if (m_startSpin)
        m_startSpin->setEnabled(canEdit && hasSelection);
    if (m_heightSpin)
        m_heightSpin->setEnabled(canEdit && hasSelection);
    if (m_offsetSpin) {
        const EquipmentEntry *entry = entryById(m_selectedId);
        const bool narrow = entry && isNarrowEquipment(*entry);
        m_offsetSpin->setEnabled(canEdit && hasSelection && narrow);
    }
    if (m_sideCombo)
        m_sideCombo->setEnabled(canEdit && hasSelection);
    if (m_orientationCombo)
        m_orientationCombo->setEnabled(canEdit && hasSelection);
    if (m_unplacedList)
        m_unplacedList->setDragEnabled(canEdit);
}

void ContainerRackWidget::onPlaceClicked()
{
    if (!DatabaseManager::instance().hasPermission(QStringLiteral("equipment_edit"))) {
        QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
                             QStringLiteral("Недостаточно прав для размещения техники."));
        return;
    }
    if (m_selectedId.isEmpty() || !entryById(m_selectedId)) {
        QMessageBox::information(this, QStringLiteral("Размещение"),
                                 QStringLiteral("Выберите технику в стойке или в списке справа."));
        return;
    }
    RackSide side = RackSide::Front;
    if (m_sideCombo)
        side = static_cast<RackSide>(m_sideCombo->currentData().toInt());
    RackMountOrientation mount = RackMountOrientation::Horizontal;
    if (m_orientationCombo) {
        mount = static_cast<RackMountOrientation>(
            m_orientationCombo->currentData().toInt());
    }
    const int offsetMm = m_offsetSpin ? m_offsetSpin->value() : 0;
    QString error;
    if (!placeEquipment(m_selectedId, m_startSpin->value(), m_heightSpin->value(),
                        side, mount, offsetMm, &error)) {
        if (!error.isEmpty())
            QMessageBox::warning(this, QStringLiteral("Размещение"), error);
        return;
    }
    setViewSide(side);
}

void ContainerRackWidget::onRemoveClicked()
{
    if (!DatabaseManager::instance().hasPermission(QStringLiteral("equipment_edit"))) {
        QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
                             QStringLiteral("Недостаточно прав для изменения размещения техники."));
        return;
    }
    if (m_selectedId.isEmpty() || !isPlaced(m_selectedId))
        return;
    if (!removeEquipment(m_selectedId))
        return;
    if (m_heightSpin) {
        QSignalBlocker blocker(m_heightSpin);
        const EquipmentEntry *entry = entryById(m_selectedId);
        m_heightSpin->setValue(entry ? suggestedEquipmentHeightU(*entry) : 1);
    }
    if (m_offsetSpin) {
        QSignalBlocker blocker(m_offsetSpin);
        m_offsetSpin->setValue(0);
    }
    if (m_frontCanvas)
        m_frontCanvas->setSelectedEquipment(QString());
    if (m_rearCanvas)
        m_rearCanvas->setSelectedEquipment(QString());
    selectEquipment(m_selectedId);
}

void ContainerRackWidget::onOpenClicked()
{
    if (!m_selectedId.isEmpty())
        emit openEquipmentRequested(m_selectedId);
}

void ContainerRackWidget::onCanvasEquipmentClicked(const QString &equipmentId)
{
    setSelected(equipmentId, true);
}

void ContainerRackWidget::onCanvasUnitClicked(int unit)
{
    if (m_startSpin && unit >= 1 && unit <= m_rackHeight)
        m_startSpin->setValue(unit);
}

void ContainerRackWidget::onCanvasEquipmentActivated(const QString &equipmentId)
{
    if (!equipmentId.isEmpty() && entryById(equipmentId))
        emit openEquipmentRequested(equipmentId);
}

void ContainerRackWidget::onCanvasEquipmentDropped(const QString &equipmentId, int unit)
{
    if (!DatabaseManager::instance().hasPermission(QStringLiteral("equipment_edit"))) {
        QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
                             QStringLiteral("Недостаточно прав для размещения техники."));
        return;
    }
    const EquipmentEntry *entry = entryById(equipmentId);
    int height = entry ? suggestedEquipmentHeightU(*entry) : 1;
    int offsetMm = 0;
    RackMountOrientation mount = RackMountOrientation::Horizontal;
    if (m_placements.contains(equipmentId)) {
        const Placement old = m_placements.value(equipmentId);
        height = old.height;
        mount = old.mount;
        offsetMm = old.offsetMm;
    } else if (m_selectedId == equipmentId) {
        if (m_heightSpin)
            height = m_heightSpin->value();
        if (m_offsetSpin)
            offsetMm = m_offsetSpin->value();
        if (m_orientationCombo) {
            mount = static_cast<RackMountOrientation>(
                m_orientationCombo->currentData().toInt());
        }
    }
    const RackSide side = m_viewSide;
    QString error;
    if (!placeEquipment(equipmentId, unit, height, side, mount, offsetMm, &error)) {
        if (!error.isEmpty())
            QMessageBox::warning(this, QStringLiteral("Размещение"), error);
        return;
    }
    setSelected(equipmentId, true);
}

void ContainerRackWidget::onListSelectionChanged()
{
    if (!m_unplacedList)
        return;
    const QListWidgetItem *item = m_unplacedList->currentItem();
    if (!item)
        return;
    const QString id = item->data(Qt::UserRole).toString();
    if (id.isEmpty() || id == m_selectedId)
        return;
    setSelected(id, false);
}
