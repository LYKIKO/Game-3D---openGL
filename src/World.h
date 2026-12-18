// src/World.h
#pragma once
#include <glad/glad.h>

class World {
public:
    GLuint VAO = 0, VBO = 0, EBO = 0;
    void Init(float size = 400.0f);
    void Draw() const;
    void Destroy();
};