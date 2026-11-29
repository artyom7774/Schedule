from src.variables import *

import shutil
import json
import os


def createProject(window):
    name = window.dialog.edit.text()

    if "../" in name:
        window.dialog.log.setText(translate("log.text.impossible_project_name"))

        return

    try:
        with open(f"{PATH_TO_FOLDER}/using/{name}", "w") as file:
            pass

    except BaseException:
        window.dialog.log.setText(translate("log.text.impossible_project_name"))

        return

    if os.path.exists(f"{PATH_TO_FOLDER}/projects/{name}"):
        window.dialog.log.setText(translate("log.text.project_name_already_exists"))

        return

    if name.find(" ") != -1:
        window.dialog.log.setText(translate("log.text.project_name_must_be_without_spaces"))

        return

    os.mkdir(f"{PATH_TO_FOLDER}/projects/{name}")

    window.dialog.close()

    initProject(window, name)


def openProject(window):
    name = window.dialog.edit.currentText()

    window.dialog.close()

    initProject(window, name)


def initProject(window, project):
    window.project = project
    window.menu = "main"

    window.setWindowTitle(f"СуперЗавуч - {window.project}")

    path = f"{PATH_TO_FOLDER}/projects/{window.project}"

    if not os.path.exists(f"{path}/data"):
        os.mkdir(f"{path}/data")

    if not os.path.exists(f"{path}/requests"):
        os.mkdir(f"{path}/requests")

    if not os.path.exists(f"{path}/backups"):
        os.mkdir(f"{path}/backups")

    if not os.path.exists(f"{path}/weights.json"):
        shutil.copy(f"src/files/settings/weights.json", f"{path}/weights.json")

    with open(f"src/files/settings/weights.json", "r", encoding="utf-8") as file:
        currect = json.load(file)

    with open(f"{path}/weights.json", "r", encoding="utf-8") as file:
        weights = json.load(file)

    for name, group in currect.items():
        if name not in weights:
            weights[name] = group

        for key, value in group.items():
            if key not in weights[name]:
                weights[name][key] = value

        if name == "weights":
            for key in [key for key in weights[name] if key not in group]:
                del weights[name][key]

    with open(f"{path}/weights.json", "w", encoding="utf-8") as file:
        json.dump(weights, file, indent=4)

    parameters = {
        "working_days_per_week": 5,
        "max_lesson_count_per_day": 8,
        "classes_count": 11,
        "subjects_count": 20,
        "number_of_shifts": 2,
        "shift_crossing": 0,
        "max_lesson_for_teacher": 10,
        "subjects": [

        ],
        "classrooms": {
            "enable": False,
            "rooms": {

            }
        },
        "classes": {
            "count": [

            ],
            "shift": [

            ],
            "lessons": {

            }
        },
        "teachers": {

        },
        "groups": {

        },
        "constants": {

        },
        "display": {
            "time": {

            }
        },
        "crossing": {

        }
    }

    if not os.path.exists(f"{path}/settings.json"):
        with open(f"{path}/settings.json", "w", encoding="UTF-8") as file:
            file.write("{}")

    try:
        with open(f"{path}/settings.json", "r", encoding="UTF-8") as file:
            settings = json.load(file)

    except json.decoder.JSONDecodeError:
        with open(f"{path}/settings.json", "w", encoding="UTF-8") as file:
            file.write("{}")

        with open(f"{path}/settings.json", "r", encoding="UTF-8") as file:
            settings = json.load(file)

    for key, value in parameters.items():
        if key not in settings:
            settings[key] = value

    shiftNormalize(settings)
    teachersNormalize(settings)

    window.settings = settings

    with open(f"{path}/settings.json", "w", encoding="UTF-8") as file:
        json.dump(window.settings, file, indent=4, ensure_ascii=False)

    window.init()

    window.showMaximized()
