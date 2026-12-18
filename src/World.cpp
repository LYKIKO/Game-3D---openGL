// src/World.cpp
#include "World.h"

void World::Init(float size) {
    float h = size * 0.5f;
    float uv = size / 4.0f;
    float vertices[] = {
        // pos              // normal       // uv
        -h, 0.0f, -h,       0.0f, 1.0f, 0.0f,   0.0f, 0.0f,
         h, 0.0f, -h,       0.0f, 1.0f, 0.0f,   uv,   0.0f,
         h, 0.0f,  h,       0.0f, 1.0f, 0.0f,   uv,   uv,
        -h, 0.0f,  h,       0.0f, 1.0f, 0.0f,   0.0f, uv
    };
    unsigned int indices[] = { 0, 2, 1, 0, 3, 2 };

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);
    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);
}

void World::Draw() const {
    glBindVertexArray(VAO);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

void World::Destroy() {
    glDeleteVertexArrays(1, &VAO);
    glDeleteBuffers(1, &VBO);
    glDeleteBuffers(1, &EBO);
}