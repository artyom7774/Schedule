from PySide6.QtWidgets import QFrame, QTextEdit, QWidget, QPushButton, QLabel, QLineEdit, QScrollArea, QVBoxLayout, QGridLayout, QStyle, QStyleOptionButton, QStylePainter

from PySide6.QtCore import QProcess, QTimer, Qt
from PySide6.QtGui import QTextCursor

from src.modules.widgets import NoFocusPushButton, ChartWidget

from src.variables import *

import shutil
import stat
import json
import math
import time


class CollapsibleSection(QWidget):
    def __init__(self, title: str, parent=None):
        super().__init__(parent)

        self.title = title

        self.open = True
        self.row = 0

        self.header = NoFocusPushButton(parent=self)
        self.header.setFont(FONT)

        self.header.clicked.connect(self.toggle)

        self.update()

        self.content = QWidget(parent=self)

        self.grid = QGridLayout(self.content)
        self.grid.setContentsMargins(0, 2, 0, 0)
        self.grid.setHorizontalSpacing(10)
        self.grid.setVerticalSpacing(2)
        self.grid.setColumnStretch(0, 9)
        self.grid.setColumnStretch(1, 11)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(0)

        layout.addWidget(self.header)
        layout.addWidget(self.content)

    def addRow(self, label: QLabel, edit: QLineEdit) -> None:
        label.setMinimumHeight(30)
        edit.setMinimumHeight(30)

        self.grid.addWidget(label, self.row, 0)
        self.grid.addWidget(edit, self.row, 1)

        self.row += 1

    def update(self) -> None:
        self.header.setText(f"{self.title}")

    def toggle(self) -> None:
        self.open = not self.open

        self.content.setVisible(self.open)
        self.update()


class TabRun(QWidget):
    stdTextEdit = None
    chartFrame = None
    chart = None
    buffer = ""
    consoleBuffer = ""
    process = None
    time = 0

    def __init__(self, window):
        super().__init__()

        self.window = window

        if TabRun.stdTextEdit is None:
            TabRun.stdTextEdit = QTextEdit(parent=self)

        else:
            TabRun.stdTextEdit.setParent(self)

        self.stdTextEdit = TabRun.stdTextEdit

        if TabRun.chartFrame is None:
            TabRun.chartFrame = QFrame(parent=self)
            TabRun.chartFrame.setFrameShape(QFrame.StyledPanel)

            TabRun.chart = ChartWidget([], parent=TabRun.chartFrame)

        else:
            TabRun.chartFrame.setParent(self)

        self.chartFrame = TabRun.chartFrame
        self.chart = TabRun.chart

        self.chartFrame.show()
        self.chart.show()

        self.settingsRama = QScrollArea(parent=self)
        self.settingsRama.setWidgetResizable(True)
        self.settingsRama.setFrameShape(QScrollArea.NoFrame)
        self.settingsRama.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)

        self.settingsContent = QWidget()
        self.sectionsLayout = QVBoxLayout(self.settingsContent)
        self.sectionsLayout.setContentsMargins(0, 0, 0, 0)
        self.sectionsLayout.setSpacing(2)

        self.settingsRama.setWidget(self.settingsContent)
        self.settingsRama.show()

        self.objects = {}

        self.kempe = {}
        self.parameters = {}
        self.weights = {}

        self.initializate()

        self.chart.setNames(list(self.weights.keys()))

        self.stdTextEdit.setReadOnly(True)
        self.stdTextEdit.setFont(ANOTHER_FONT)
        self.stdTextEdit.show()

        self.runPushButton = QPushButton(parent=self)
        self.runPushButton.clicked.connect(lambda: self.runPushButtonClicked())
        self.runPushButton.setText(translate("menu.main.tab.run.run"))
        self.runPushButton.setFont(FONT)
        self.runPushButton.show()

        self.warningsPushButton = QPushButton(parent=self)
        self.warningsPushButton.clicked.connect(lambda: self.runPushButtonClicked(warnings=1))
        self.warningsPushButton.setText(translate("menu.main.tab.run.warnings"))
        self.warningsPushButton.setFont(FONT)
        self.warningsPushButton.show()

        self.number = 0
        self.timer = None

        self.timeLabel = QLabel(parent=self)
        self.timeLabel.setFont(FONT)
        self.timeLabel.show()

    def load(self, name: str) -> dict:
        try:
            with open(f"{PATH_TO_FOLDER}/projects/{self.window.project}/weights.json", "r", encoding="utf-8") as file:
                return json.load(file)[name]

        except FileNotFoundError:
            return {}

        except KeyError:
            shutil.copy(f"src/files/settings/weights.json", f"{PATH_TO_FOLDER}/projects/{self.window.project}/weights.json")

        return self.load(name)

    def save(self, name: str, data: dict) -> None:
        with open(f"{PATH_TO_FOLDER}/projects/{self.window.project}/weights.json", "r", encoding="utf-8") as file:
            var = json.load(file)

        var[name] = data

        with open(f"{PATH_TO_FOLDER}/projects/{self.window.project}/weights.json", "w", encoding="utf-8") as file:
            json.dump(var, file, indent=4, ensure_ascii=False)

    def data(self, type: str) -> dict:
        return self.kempe if type == "kempe" else (self.weights if type == "weights" else self.parameters)

    def parse(self, type: str, text: str):
        if type == "weights":
            return int(text)

        try:
            return int(text)

        except ValueError:
            return float(text)

    def initializate(self):
        while self.sectionsLayout.count():
            item = self.sectionsLayout.takeAt(0)

            widget = item.widget()

            if widget is not None:
                widget.setParent(None)
                widget.deleteLater()

        self.objects = {}

        self.weights = self.load("weights")
        self.parameters = self.load("parameters")
        self.kempe = self.load("kempe")

        if self.parameters.pop("cooling", None) is not None:
            self.save("parameters", self.parameters)

        labels = []

        for type in ("parameters", "weights", "kempe"):
            data = self.data(type)

            if not data:
                continue

            section = CollapsibleSection(translate(f"menu.main.tab.run.{type}"))
            section.setParent(self.settingsContent)

            for name, value in data.items():
                if (type, name) == ("parameters", "edit"):
                    continue

                label = QLabel(translate(f"{type}.{name}") + ":")
                label.setFont(FONT)

                edit = QLineEdit(str(value))
                edit.setFont(FONT)
                edit.editingFinished.connect(lambda f=type, n=name: self.valueLineEditEditingFinished(f, n))

                section.addRow(label, edit)
                labels.append(label)

                self.objects[f"label_{type}_{name}"] = label
                self.objects[f"edit_{type}_{name}"] = edit

            self.sectionsLayout.addWidget(section)

        if labels:
            width = max(label.sizeHint().width() for label in labels) + 2

            for label in labels:
                label.setMinimumWidth(width)

        self.sectionsLayout.addStretch(1)

    def valueLineEditEditingFinished(self, type: str, name: str):
        if f"edit_{type}_{name}" not in self.objects:
            return

        edit = self.objects[f"edit_{type}_{name}"]
        text = edit.text()

        data = self.data(type)

        try:
            value = self.parse(type, text)

        except (ValueError, TypeError):
            edit.setText(str(data[name]))

            return

        data[name] = value

        self.save(type, data)

    def runPushButtonClicked(self, warnings: int = 0):
        try:
            if self.process and self.process.state() != QProcess.NotRunning:
                return

        except RuntimeError:
            pass

        try:
            edit = self.window.objects.get("edit_process")

            if edit is not None and edit.state() != QProcess.NotRunning:
                return

        except RuntimeError:
            pass

        for name in list(self.weights.keys()):
            self.valueLineEditEditingFinished("weights", name)

        for name in list(self.parameters.keys()):
            self.valueLineEditEditingFinished("parameters", name)

        for name in list(self.kempe.keys()):
            self.valueLineEditEditingFinished("kempe", name)

        self.time = time.time()
        self.number = 0

        self.timer = QTimer()
        self.timer.timeout.connect(self.counter)
        self.timer.start(1000)

        self.stdTextEdit.clear()

        self.chart.clear(int(self.parameters["iterations"]))

        TabRun.buffer = ""
        TabRun.consoleBuffer = ""

        self.runPushButton.setDisabled(True)
        self.warningsPushButton.setDisabled(True)

        TabRun.process = QProcess(self)

        self.process.setProcessChannelMode(QProcess.MergedChannels)

        self.process.readyReadStandardOutput.connect(self.stdout)
        self.process.readyReadStandardError.connect(self.stderr)
        self.process.finished.connect(self.finish)

        args = [
            "--weights",       f"{PATH_TO_FOLDER}/projects/{self.window.project}/weights.json",
            "--input",         f"{PATH_TO_FOLDER}/projects/{self.window.project}/settings.json",
            "--output",        f"{PATH_TO_FOLDER}/projects/{self.window.project}/answer.json",

            "--iterations",    f"{self.parameters['iterations']}",
            "--print",         f"1000000",

            "--kempe-chance",  f"{self.kempe['chance']}",
            "--kempe-units",   f"{self.kempe['units']}",

            "--warnings",      f"{warnings}"
        ]

        executable = "src/modules/solve.exe" if os.name == "nt" else "./src/modules/solve"

        if os.name != "nt":
            mode = os.stat(executable).st_mode
            os.chmod(executable, mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)

        print(executable, " ".join(args))

        self.process.start(executable, args)

    def counter(self):
        self.number += 1

        self.timeLabel.setText(translate("menu.main.tab.run.time_passed") + ": " + str(self.number) + " s")

    def update(self):
        cursor = self.stdTextEdit.textCursor()
        cursor.movePosition(QTextCursor.End)

        self.stdTextEdit.setTextCursor(cursor)
        self.stdTextEdit.ensureCursorVisible()

    def stdout(self):
        text = bytes(self.process.readAllStandardOutput()).decode("utf-8", errors="replace")

        self.show(text)

        self.feed(text)

    @staticmethod
    def isFirstPrint(line: str) -> bool:
        line = line.strip()

        if not line.startswith("[PRINT]"):
            return False

        head = line[len("[PRINT]"):].partition("|")[0].split()

        try:
            return len(head) > 0 and float(head[0]) == 0

        except ValueError:
            return False

    def show(self, text: str, flush: bool = False) -> None:
        TabRun.consoleBuffer += text

        *lines, TabRun.consoleBuffer = TabRun.consoleBuffer.split("\n")

        shown = [line + "\n" for line in lines if not self.isFirstPrint(line)]

        if flush and TabRun.consoleBuffer:
            if not self.isFirstPrint(TabRun.consoleBuffer):
                shown.append(TabRun.consoleBuffer)

            TabRun.consoleBuffer = ""

        if shown:
            self.update()
            self.stdTextEdit.insertPlainText("".join(shown))
            self.update()

    def stderr(self):
        text = bytes(self.process.readAllStandardError()).decode("utf-8", errors="replace")

        self.update()
        self.stdTextEdit.insertPlainText(text)
        self.update()

        self.feed(text)

    def feed(self, text: str) -> None:
        *lines, TabRun.buffer = (TabRun.buffer + text).split("\n")

        for line in lines:
            self.parseLine(line)

    def parseLine(self, line: str) -> None:
        line = line.strip()

        if not line.startswith("[PRINT]") or TabRun.chart is None:
            return

        head, _, tail = line[len("[PRINT]"):].partition("|")

        try:
            iteration, temperature, total = (float(item) for item in head.split()[:3])
            values = [float(item) for item in tail.split()]

        except ValueError:
            return

        if len(head.split()) < 3 or not all(math.isfinite(item) for item in (iteration, temperature, total, *values)):
            return

        try:
            TabRun.chart.addPoint(iteration, temperature, total, values)

        except RuntimeError:
            TabRun.chart = None

    def finish(self, code, status):
        self.runPushButton.setDisabled(False)
        self.warningsPushButton.setDisabled(False)

        self.timer.stop()

        self.show("", flush=True)

        if TabRun.buffer:
            self.parseLine(TabRun.buffer)

            TabRun.buffer = ""

        self.update()
        self.stdTextEdit.insertPlainText(f"\n=== Process finished with exit code {code} ===\n")
        self.update()

        backup = f"{PATH_TO_FOLDER}/projects/{self.window.project}/answer.backup.json"

        if os.path.exists(backup):
            os.remove(backup)

        self.window.objects.pop("history", None)

        TabRun.init(self.window, ignore=[TAB_RUN])

    def stop(self):
        if self.process is not None and self.process.state() != QProcess.NotRunning:
            self.process.terminate()

            if not self.process.waitForFinished(1000):
                self.process.kill()

                self.process.waitForFinished()
