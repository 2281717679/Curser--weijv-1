#include "gui_app.h"

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    PureEventGUIApp app;
    if (!app.initialize(1280, 720)) {
        return 1;
    }
    app.run();
    app.shutdown();
    return 0;
}
