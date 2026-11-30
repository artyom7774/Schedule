from PySide6.QtWidgets import QWidget
from PySide6.QtCore import Qt, QPointF, QRectF, Property
from PySide6.QtGui import QPainter, QColor, QPen, QPainterPath, QFont, QFontMetrics, QPalette

from src.modules.translate import translate

import bisect
import math

COLORS = ["#e6194b", "#3cb44b", "#4363d8", "#f58231", "#911eb4", "#00a6a6", "#f032e6", "#9a6324", "#808000", "#e6a800", "#469990", "#7f7f7f"]

TOTAL = "total"


def short(value: float) -> str:
    absolute = abs(value)

    for limit, suffix in ((1e9, "G"), (1e6, "M"), (1e3, "k")):
        if absolute >= limit:
            return f"{value / limit:.2f}".rstrip("0").rstrip(".") + suffix

    if absolute >= 1 or value == 0:
        return f"{value:.0f}"

    return f"{value:.3g}"


def niceTicks(low: float, high: float, count: int = 6) -> list:
    span = high - low

    if span <= 0:
        return [low]

    raw = span / max(count, 1)
    magnitude = 10 ** math.floor(math.log10(raw))

    step = magnitude * 10

    for multiplier in (1, 2, 2.5, 5, 10):
        if multiplier * magnitude >= raw:
            step = multiplier * magnitude

            break

    ticks = []
    value = math.ceil(low / step) * step

    while value <= high + step * 1e-9:
        ticks.append(value)

        value += step

    return ticks


class ChartWidget(QWidget):
    LEGEND_WIDTH = 310

    def __init__(self, names: list, parent=None):
        super().__init__(parent)

        self.setMouseTracking(True)
        self.setMinimumHeight(120)

        font = QFont(self.font())
        font.setPixelSize(13)

        self.setFont(font)

        self._hoverBackground = QColor()
        self._hoverBorder = QColor()

        self._hoverText = QColor()
        self._hoverLine = QColor()

        self._hoverRadius = 1

        self.names = list(names) + [TOTAL]
        self.count = len(names)

        self.visible = {name: name != TOTAL for name in self.names}

        self.xs = []
        self.temperatures = []
        self.series = {name: [] for name in self.names}

        self.limit = 0

        self.viewMin = None
        self.viewMax = None

        self.hover = None

        self.dragging = False
        self.dragOrigin = None

        self.legendRects = {}

    def getHoverBackground(self) -> QColor:
        return self._hoverBackground

    def setHoverBackground(self, value: QColor) -> None:
        self._hoverBackground = QColor(value)
        self.update()

    def getHoverBorder(self) -> QColor:
        return self._hoverBorder

    def setHoverBorder(self, value: QColor) -> None:
        self._hoverBorder = QColor(value)
        self.update()

    def getHoverText(self) -> QColor:
        return self._hoverText

    def setHoverText(self, value: QColor) -> None:
        self._hoverText = QColor(value)
        self.update()

    def getHoverLine(self) -> QColor:
        return self._hoverLine

    def setHoverLine(self, value: QColor) -> None:
        self._hoverLine = QColor(value)
        self.update()

    def getHoverRadius(self) -> int:
        return self._hoverRadius

    def setHoverRadius(self, value: int) -> None:
        self._hoverRadius = int(value)

        self.update()

    hoverBackground = Property(QColor, getHoverBackground, setHoverBackground)
    hoverBorder = Property(QColor, getHoverBorder, setHoverBorder)

    hoverText = Property(QColor, getHoverText, setHoverText)
    hoverLine = Property(QColor, getHoverLine, setHoverLine)

    hoverRadius = Property(int, getHoverRadius, setHoverRadius)

    def setNames(self, names: list) -> None:
        if list(names) + [TOTAL] == self.names:
            return

        self.names = list(names) + [TOTAL]
        self.count = len(names)

        self.visible = {name: self.visible.get(name, name != TOTAL) for name in self.names}

        self.clear(self.limit)

    def clear(self, limit: int = 0) -> None:
        self.limit = limit

        self.xs = []
        self.temperatures = []

        self.series = {name: [] for name in self.names}

        self.viewMin = None
        self.viewMax = None

        self.hover = None

        self.update()

    def addPoint(self, iteration: float, temperature: float, total: float, values: list) -> None:
        values = list(values)[:self.count]
        values += [0.0] * (self.count - len(values))

        self.xs.append(float(iteration))
        self.temperatures.append(float(temperature))

        for name, value in zip(self.names[:-1], values):
            self.series[name].append(float(value))

        self.series[TOTAL].append(float(total))

        self.update()

    def label(self, name: str) -> str:
        if name == TOTAL:
            return translate("menu.main.tab.run.chart.total")

        return translate(f"weights.{name}")

    def color(self, name: str) -> QColor:
        if name == TOTAL:
            return self.palette().color(QPalette.Text)

        return QColor(COLORS[self.names.index(name) % len(COLORS)])

    def legendWidth(self) -> int:
        return min(self.LEGEND_WIDTH, int(self.width() * 0.42))

    def plotRect(self) -> QRectF:
        return QRectF(60, 10, max(self.width() - self.legendWidth() - 60 - 14, 10), max(self.height() - 10 - 30, 10))

    def bounds(self) -> tuple:
        if self.limit > 0:
            return 0.0, float(self.limit)

        if self.xs:
            return self.xs[0], self.xs[-1]

        return 0.0, 1.0

    def xRange(self) -> tuple:
        bounds = self.bounds()

        low = bounds[0] if self.viewMin is None else self.viewMin
        high = bounds[1] if self.viewMax is None else self.viewMax

        if high <= low:
            high = low + 1

        return low, high

    def yRange(self) -> tuple:
        low, high = self.xRange()

        first = max(bisect.bisect_left(self.xs, low) - 1, 0)
        last = min(bisect.bisect_right(self.xs, high) + 1, len(self.xs))

        top = None
        bottom = 0.0

        for name in self.names:
            if not self.visible[name]:
                continue

            for value in self.series[name][first:last]:
                top = value if top is None else max(top, value)

                bottom = min(bottom, value)

        if top is None:
            return 0.0, 1.0

        if top <= bottom:
            top = bottom + 1

        return bottom, top + (top - bottom) * 0.06

    def toPixel(self, rect: QRectF, x: float, y: float, xr: tuple, yr: tuple) -> QPointF:
        px = rect.left() + (x - xr[0]) / (xr[1] - xr[0]) * rect.width()
        py = rect.bottom() - (y - yr[0]) / (yr[1] - yr[0]) * rect.height()

        return QPointF(px, py)

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.setRenderHint(QPainter.Antialiasing, True)

        palette = self.palette()

        text = palette.color(QPalette.Text)
        grid = QColor(text)
        grid.setAlpha(40)

        painter.fillRect(self.rect(), palette.color(QPalette.Base))

        rect = self.plotRect()

        painter.setPen(QPen(grid, 1))
        painter.drawRect(rect)

        if not self.xs and not self.limit:
            painter.setPen(text)
            painter.drawText(rect, Qt.AlignCenter, translate("menu.main.tab.run.chart.empty"))

            self.drawLegend(painter, None)

            return

        xr = self.xRange()
        yr = self.yRange()

        metrics = QFontMetrics(self.font())

        for tick in niceTicks(yr[0], yr[1]):
            y = self.toPixel(rect, xr[0], tick, xr, yr).y()

            painter.setPen(QPen(grid, 1))
            painter.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y))

            painter.setPen(text)
            painter.drawText(QRectF(0, y - 10, rect.left() - 6, 20), Qt.AlignRight | Qt.AlignVCenter, short(tick))

        for tick in niceTicks(xr[0], xr[1], 6):
            x = self.toPixel(rect, tick, yr[0], xr, yr).x()

            painter.setPen(QPen(grid, 1))
            painter.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()))

            painter.setPen(text)
            painter.drawText(QRectF(x - 40, rect.bottom() + 4, 80, 20), Qt.AlignCenter, short(tick))

        painter.save()
        painter.setClipRect(rect)

        first = max(bisect.bisect_left(self.xs, xr[0]) - 1, 0)
        last = min(bisect.bisect_right(self.xs, xr[1]) + 1, len(self.xs))

        for name in self.names:
            if not self.visible[name]:
                continue

            values = self.series[name]

            path = QPainterPath()

            for index in range(first, last):
                point = self.toPixel(rect, self.xs[index], values[index], xr, yr)

                if index == first:
                    path.moveTo(point)

                else:
                    path.lineTo(point)

            pen = QPen(self.color(name), 2)

            if name == TOTAL:
                pen.setStyle(Qt.DashLine)

            painter.setPen(pen)
            painter.setBrush(Qt.NoBrush)
            painter.drawPath(path)

        painter.restore()

        if self.hover is not None and 0 <= self.hover < len(self.xs):
            index = self.hover

            x = self.toPixel(rect, self.xs[index], yr[0], xr, yr).x()

            lineColor = self._hoverLine if self._hoverLine.isValid() else text
            painter.setPen(QPen(lineColor, 1, Qt.DashLine))
            painter.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()))

            for name in self.names:
                if not self.visible[name]:
                    continue

                point = self.toPixel(rect, self.xs[index], self.series[name][index], xr, yr)

                painter.setPen(Qt.NoPen)
                painter.setBrush(self.color(name))
                painter.drawEllipse(point, 3, 3)

            lines = [
                f"{translate('menu.main.tab.run.chart.iteration')}: {self.xs[index]:.0f}",
                f"{translate('menu.main.tab.run.chart.temperature')}: {self.temperatures[index]:.6g}"
            ]

            width = max(metrics.horizontalAdvance(line) for line in lines) + 14
            height = len(lines) * (metrics.height() + 2) + 8

            left = x + 10

            if left + width > rect.right():
                left = x - 10 - width

            box = QRectF(left, rect.top() + 6, width, height)

            if self._hoverBackground.isValid():
                background = QColor(self._hoverBackground)

            else:
                background = QColor(palette.color(QPalette.ToolTipBase))
                background.setAlpha(235)

            borderColor = self._hoverBorder if self._hoverBorder.isValid() else grid
            textColor = self._hoverText if self._hoverText.isValid() else palette.color(QPalette.ToolTipText)

            painter.setPen(QPen(borderColor, 1))

            painter.setBrush(background)
            painter.drawRoundedRect(box, self._hoverRadius, self._hoverRadius)

            painter.setPen(textColor)

            for number, line in enumerate(lines):
                painter.drawText(QPointF(box.left() + 7, box.top() + 4 + metrics.ascent() + number * (metrics.height() + 2)), line)

        self.drawLegend(painter, self.hover if self.hover is not None else (len(self.xs) - 1 if self.xs else None))

    def drawLegend(self, painter: QPainter, index) -> None:
        palette = self.palette()
        text = palette.color(QPalette.Text)

        metrics = QFontMetrics(self.font())

        left = self.width() - self.legendWidth() + 4
        width = self.legendWidth() - 10

        rows = len(self.names)

        available = self.height() - 20 - metrics.height() - 6
        rowHeight = max(min(available // rows, 24), 15)

        top = 8

        if index is not None and self.xs:
            painter.setPen(text)
            painter.drawText(
                QRectF(left, top, width, metrics.height() + 2),
                Qt.AlignLeft | Qt.AlignVCenter,
                f"{translate('menu.main.tab.run.chart.iteration')}: {self.xs[index]:.0f}"
            )

        top += metrics.height() + 6

        self.legendRects = {}

        for number, name in enumerate(self.names):
            row = QRectF(left, top + number * rowHeight, width, rowHeight)

            self.legendRects[name] = row

            visible = self.visible[name]

            painter.setOpacity(1.0 if visible else 0.4)

            color = self.color(name)

            painter.setPen(QPen(color, 1))
            painter.setBrush(color if visible else Qt.NoBrush)
            painter.drawRoundedRect(QRectF(row.left() + 2, row.center().y() - 5, 10, 10), 2, 2)

            value = ""

            if index is not None and self.xs:
                value = short(self.series[name][index]) if abs(self.series[name][index]) >= 1e5 else f"{self.series[name][index]:.0f}"

            valueWidth = metrics.horizontalAdvance(value) + 6

            painter.setPen(text)

            labelRect = QRectF(row.left() + 18, row.top(), width - 18 - valueWidth, row.height())

            painter.drawText(labelRect, Qt.AlignLeft | Qt.AlignVCenter, metrics.elidedText(self.label(name), Qt.ElideRight, int(labelRect.width())))
            painter.drawText(QRectF(row.right() - valueWidth, row.top(), valueWidth, row.height()), Qt.AlignRight | Qt.AlignVCenter, value)

            painter.setOpacity(1.0)

        hint = QRectF(left, top + rows * rowHeight + 4, width, self.height() - (top + rows * rowHeight + 4))

        if hint.height() >= metrics.height():
            faded = QColor(text)
            faded.setAlpha(120)

            painter.setPen(faded)
            painter.drawText(hint, Qt.AlignLeft | Qt.AlignTop | Qt.TextWordWrap, translate("menu.main.tab.run.chart.hint"))

    def legendAt(self, point: QPointF):
        for name, row in self.legendRects.items():
            if row.contains(point):
                return name

        return None

    def indexAt(self, x: float):
        if not self.xs:
            return None

        rect = self.plotRect()

        if not (rect.left() <= x <= rect.right()):
            return None

        low, high = self.xRange()

        value = low + (x - rect.left()) / rect.width() * (high - low)

        index = bisect.bisect_left(self.xs, value)

        if index >= len(self.xs):
            return len(self.xs) - 1

        if index > 0 and abs(self.xs[index - 1] - value) <= abs(self.xs[index] - value):
            return index - 1

        return index

    def mousePressEvent(self, event):
        point = event.position()

        if event.button() == Qt.LeftButton:
            name = self.legendAt(point)

            if name is not None:
                self.visible[name] = not self.visible[name]

                self.update()

                return

            if self.plotRect().contains(point) and self.xs:
                self.dragging = True
                self.dragOrigin = (point.x(), *self.xRange())

                self.setCursor(Qt.ClosedHandCursor)

    def mouseReleaseEvent(self, event):
        if event.button() == Qt.LeftButton and self.dragging:
            self.dragging = False

            self.setCursor(Qt.ArrowCursor)

    def mouseMoveEvent(self, event):
        point = event.position()

        if self.dragging and self.dragOrigin is not None:
            rect = self.plotRect()

            start, low, high = self.dragOrigin

            shift = (start - point.x()) / rect.width() * (high - low)

            self.setView(low + shift, high + shift)

            return

        self.hover = self.indexAt(point.x()) if self.plotRect().contains(point) else None

        self.setCursor(Qt.PointingHandCursor if self.legendAt(point) is not None else Qt.ArrowCursor)

        self.update()

    def leaveEvent(self, event):
        self.hover = None

        self.update()

    def wheelEvent(self, event):
        if not self.xs:
            return

        rect = self.plotRect()
        point = event.position()

        if not rect.contains(point):
            return

        low, high = self.xRange()

        factor = 0.8 if event.angleDelta().y() > 0 else 1.25

        anchor = low + (point.x() - rect.left()) / rect.width() * (high - low)

        self.setView(anchor - (anchor - low) * factor, anchor + (high - anchor) * factor)

        event.accept()

    def mouseDoubleClickEvent(self, event):
        if self.legendAt(event.position()) is None:
            self.viewMin = None
            self.viewMax = None

            self.update()

    def setView(self, low: float, high: float) -> None:
        bounds = self.bounds()

        full = bounds[1] - bounds[0]

        if full <= 0:
            return

        span = min(max(high - low, full / 500), full)
        low = min(max(low, bounds[0]), bounds[1] - span)

        if span >= full:
            self.viewMin = None
            self.viewMax = None

        else:
            self.viewMin = low
            self.viewMax = low + span

        self.update()
