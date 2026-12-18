#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <iostream>
#include "Game.h"

int main() {
    if (!glfwInit()) {
        std::cerr << "[FATAL] Failed to initialize GLFW.\n";
        return -1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);

    Settings settings;
    settings.Load("config.ini");

    GLFWmonitor* monitor = nullptr;
    if (settings.displayMode == DisplayMode::ExclusiveFullscreen) {
        monitor = glfwGetPrimaryMonitor();
    }

    GLFWwindow* window = glfwCreateWindow(
        settings.displayWidth, settings.displayHeight,
        "Remy OpenGL 4.6 3D Game", monitor, nullptr
    );
    if (!window) {
        std::cerr << "[FATAL] Failed to create OpenGL 4.6 window.\n";
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        std::cerr << "[FATAL] Failed to initialize GLAD.\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }

    Game game(window, settings);
    if (!game.Initialize()) {
        std::cerr << "[FATAL] Game initialization failed.\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }

    game.Run();
    game.Shutdown();

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}