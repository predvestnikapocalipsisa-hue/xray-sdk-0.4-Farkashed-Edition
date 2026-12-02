addon_info = {
    "id": "cat_video",
    "name": "Видео с котиками",
    "version": "1.0.0",
    "api_version": 1,
    "description": "Добавляет кнопку видео с котятами в Properties или панель Scripts на старых хостах.",
    "editors": ["level"],
}

import xray


VIDEO_URL = "https://www.youtube.com/watch?v=4dDt5OxKR2M"


def draw_properties(context):
    xray.ui.text("Немного котиков для перерыва")
    if xray.ui.button("Открыть видео с котиками"):
        open_video()


def open_video():
    app = getattr(xray, "app", None)
    open_url = getattr(app, "open_url", None)
    if callable(open_url):
        try:
            open_url(VIDEO_URL)
            return
        except RuntimeError as error:
            xray.log("Встроенное открытие ссылки недоступно:", error)

    import webbrowser
    if not webbrowser.open(VIDEO_URL):
        xray.log("Не удалось открыть ссылку в браузере:", VIDEO_URL)


def register():
    register_in_properties = getattr(xray, "properties_panel", None)
    if callable(register_in_properties):
        try:
            register_in_properties("cat_video.properties", "Котики")(draw_properties)
            return
        except RuntimeError as error:
            xray.log("Хост Properties API не обновлён; использую отдельную панель:", error)

    xray.panel("cat_video.panel", "Видео с котиками")(draw_properties)


def unregister():
    pass
