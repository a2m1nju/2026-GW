/*
Copyright 2022 Lee Taek Hee (Tech University of Korea)

This program is free software: you can redistribute it and/or modify
it under the terms of the What The Hell License. Do it plz.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY.
*/

#include "stdafx.h"
#include "Game.h"
#include <iostream>
#include "Dependencies\glew.h"
#include "Dependencies\freeglut.h"

#include "Renderer.h"
#include "CallbackActor.h"
#include "PerformanceProfiler.h"
#include "SceneGraph.h"
#include <cmath>
#include <algorithm>
#include <sstream>
#include <unordered_map>
#include <vector>
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#pragma comment(lib, "gdiplus.lib")

Renderer* g_Renderer = NULL;
std::unique_ptr<SceneGraph> g_SceneGraph;

const int WINDOW_W = 1440;
const int WINDOW_H = 1080;
const float WORLD_W = 800.0f;
const float WORLD_H = 600.0f;
float playerX = 400.0f;
float playerY = 285.0f;
// The generated submarine sprite faces left in its original texture.
bool playerFacingRight = false;
float oxygen = 100.0f;
int score = 0;
bool fishFound[3] = {false, false, false};
int lastTick = 0;
float photoFlashRemaining = 0.0f;
std::string lastDiscovery;
bool screenshotSaved = false;
float gameTimeSeconds = 0.0f;
GLuint postProcessFBO = 0;
GLuint hdrSceneTexture = 0;
GLuint postProcessShader = 0;
GLuint postProcessVBO = 0;
bool postProcessReady = false;
bool renderingSceneToHDR = false;
GLuint spriteTexture = 0;
GLuint backgroundTexture = 0;
GLuint levelTexture = 0;
GLuint spriteShader = 0;
GLuint spriteVBO = 0;
bool spriteRendererReady = false;
bool backgroundRendererReady = false;
bool levelTextureReady = false;
ULONG_PTR gdiplusToken = 0;

struct CachedMesh
{
    GLuint vbo = 0;
    GLsizei vertexCount = 0;
};

std::unordered_map<std::string, CachedMesh> meshCache;

enum class PickupType
{
    Soul,
    Health,
    Weapon,
    Magnet
};

struct Enemy
{
    float x, y;
    float health;
    float speed;
    float attackTimer;
    int spriteIndex;
};

struct Projectile
{
    float x, y;
    float vx, vy;
    float life;
    int damage;
};

struct Pickup
{
    float x, y;
    PickupType type;
};

std::vector<Enemy> enemies;
std::vector<Projectile> projectiles;
std::vector<Pickup> pickups;
float playerHealth = 100.0f;
float playerMaxHealth = 100.0f;
int playerLevel = 1;
int playerExperience = 0;
int experienceToNextLevel = 30;
int projectileDamage = 2;
float projectileCooldown = 0.85f;
float projectileTimer = 0.0f;
float spawnTimer = 0.0f;
float magnetTimer = 0.0f;
float dashCooldown = 0.0f;
float dashFlashTimer = 0.0f;
int enemiesSpawned = 0;
int enemiesDefeated = 0;
bool levelComplete = false;

void BindSceneTarget()
{
    if (postProcessReady && renderingSceneToHDR)
        glBindFramebuffer(GL_FRAMEBUFFER, postProcessFBO);
}

std::string ReadTextFile(const char* filePath)
{
    std::ifstream file(filePath);
    if (!file.is_open())
    {
        std::cout << "Failed to load shader: " << filePath << "\n";
        return {};
    }

    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

GLuint CompileShader(GLenum type, const std::string& source, const char* filePath)
{
    GLuint shader = glCreateShader(type);
    const char* shaderSource = source.c_str();
    glShaderSource(shader, 1, &shaderSource, nullptr);
    glCompileShader(shader);

    GLint success = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success)
    {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::cout << "Shader compile error (" << filePath << "): " << log << "\n";
    }
    return shader;
}

GLuint LoadShaderProgram(const char* vertexPath, const char* fragmentPath)
{
    const std::string vertexSource = ReadTextFile(vertexPath);
    const std::string fragmentSource = ReadTextFile(fragmentPath);
    if (vertexSource.empty() || fragmentSource.empty())
        return 0;

    GLuint vertexShader = CompileShader(GL_VERTEX_SHADER, vertexSource, vertexPath);
    GLuint fragmentShader = CompileShader(GL_FRAGMENT_SHADER, fragmentSource, fragmentPath);
    GLuint program = glCreateProgram();
    glAttachShader(program, vertexShader);
    glAttachShader(program, fragmentShader);
    glLinkProgram(program);
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
    return program;
}

const CachedMesh& CacheMesh(const std::string& name, const float* vertices, size_t byteSize, GLsizei vertexCount)
{
    const auto existing = meshCache.find(name);
    if (existing != meshCache.end())
        return existing->second;

    CachedMesh mesh;
    mesh.vertexCount = vertexCount;
    glGenBuffers(1, &mesh.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, byteSize, vertices, GL_STATIC_DRAW);
    return meshCache.emplace(name, mesh).first->second;
}

void InitializeSpriteRenderer()
{
    Gdiplus::GdiplusStartupInput startupInput;
    if (Gdiplus::GdiplusStartup(&gdiplusToken, &startupInput, nullptr) != Gdiplus::Ok)
        return;
    Gdiplus::Bitmap image(L"Assets/OceanSprites.png");
    if (image.GetLastStatus() != Gdiplus::Ok)
        return;
    UINT width = image.GetWidth();
    UINT height = image.GetHeight();
    std::vector<unsigned char> pixels(width * height * 4);
    for (UINT y = 0; y < height; ++y)
    {
        for (UINT x = 0; x < width; ++x)
        {
            Gdiplus::Color color;
            image.GetPixel(x, y, &color);
            size_t pixel = (static_cast<size_t>(y) * width + x) * 4;
            pixels[pixel] = color.GetR();
            pixels[pixel + 1] = color.GetG();
            pixels[pixel + 2] = color.GetB();
            pixels[pixel + 3] = color.GetA();
        }
    }
    glGenTextures(1, &spriteTexture);
    glBindTexture(GL_TEXTURE_2D, spriteTexture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    Gdiplus::Bitmap background(L"Assets/OceanBackground.png");
    if (background.GetLastStatus() == Gdiplus::Ok)
    {
        UINT backgroundWidth = background.GetWidth();
        UINT backgroundHeight = background.GetHeight();
        std::vector<unsigned char> backgroundPixels(backgroundWidth * backgroundHeight * 4);
        for (UINT y = 0; y < backgroundHeight; ++y)
        {
            for (UINT x = 0; x < backgroundWidth; ++x)
            {
                Gdiplus::Color color;
                background.GetPixel(x, y, &color);
                size_t pixel = (static_cast<size_t>(y) * backgroundWidth + x) * 4;
                backgroundPixels[pixel] = color.GetR();
                backgroundPixels[pixel + 1] = color.GetG();
                backgroundPixels[pixel + 2] = color.GetB();
                backgroundPixels[pixel + 3] = color.GetA();
            }
        }
        glGenTextures(1, &backgroundTexture);
        glBindTexture(GL_TEXTURE_2D, backgroundTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, backgroundWidth, backgroundHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     backgroundPixels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        backgroundRendererReady = true;
    }

    Gdiplus::Bitmap levelSprites(L"Assets/Level1Sprites.png");
    if (levelSprites.GetLastStatus() == Gdiplus::Ok)
    {
        UINT levelWidth = levelSprites.GetWidth();
        UINT levelHeight = levelSprites.GetHeight();
        std::vector<unsigned char> levelPixels(levelWidth * levelHeight * 4);
        for (UINT y = 0; y < levelHeight; ++y)
        {
            for (UINT x = 0; x < levelWidth; ++x)
            {
                Gdiplus::Color color;
                levelSprites.GetPixel(x, y, &color);
                size_t pixel = (static_cast<size_t>(y) * levelWidth + x) * 4;
                levelPixels[pixel] = color.GetR();
                levelPixels[pixel + 1] = color.GetG();
                levelPixels[pixel + 2] = color.GetB();
                levelPixels[pixel + 3] = color.GetA();
            }
        }
        glGenTextures(1, &levelTexture);
        glBindTexture(GL_TEXTURE_2D, levelTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, levelWidth, levelHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     levelPixels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        levelTextureReady = true;
    }

    spriteShader = LoadShaderProgram("./Shaders/Sprite.vs", "./Shaders/Sprite.fs");
    float quad[] = {-0.5f, -0.5f, 0.f, 0.f, 0.5f, -0.5f, 1.f, 0.f, 0.5f,  0.5f, 1.f, 1.f,
                    -0.5f, -0.5f, 0.f, 0.f, 0.5f, 0.5f,  1.f, 1.f, -0.5f, 0.5f, 0.f, 1.f};
    spriteVBO = CacheMesh("SpriteQuad", quad, sizeof(quad), 6).vbo;
    spriteRendererReady = spriteShader != 0;
}

void DrawSprite(float x, float y, float width, float height, int spriteIndex, bool flipX = false)
{
    if (!spriteRendererReady)
        return;
    BindSceneTarget();
    glUseProgram(spriteShader);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, spriteTexture);
    glUniform1i(glGetUniformLocation(spriteShader, "u_Sprite"), 0);
    glUniform2f(glGetUniformLocation(spriteShader, "u_Position"), (x - WORLD_W * .5f) * 2.0f / WORLD_W,
                (WORLD_H * .5f - y) * 2.0f / WORLD_H);
    glUniform2f(glGetUniformLocation(spriteShader, "u_Size"), width * 2.0f / WORLD_W, height * 2.0f / WORLD_H);
    const float spriteStart[] = {0.015f, 0.290f, 0.530f, 0.760f};
    const float spriteEnd[] = {0.265f, 0.505f, 0.720f, 0.985f};
    float u0 = spriteStart[spriteIndex];
    // GDI+ gives pixels top-to-bottom; invert V while sampling for OpenGL.
    glUniform4f(glGetUniformLocation(spriteShader, "u_UVRect"), u0, 1.0f, spriteEnd[spriteIndex], 0.0f);
    glUniform1f(glGetUniformLocation(spriteShader, "u_FlipX"), flipX ? 1.0f : 0.0f);
    GLint position = glGetAttribLocation(spriteShader, "a_Position");
    GLint uv = glGetAttribLocation(spriteShader, "a_UV");
    glBindBuffer(GL_ARRAY_BUFFER, spriteVBO);
    glEnableVertexAttribArray(position);
    glEnableVertexAttribArray(uv);
    glVertexAttribPointer(position, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, 0);
    glVertexAttribPointer(uv, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<void*>(sizeof(float) * 2));
    PerformanceProfiler::Get().RecordDrawCall();
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(position);
    glDisableVertexAttribArray(uv);
}

void DrawLevelSprite(float x, float y, float width, float height, int spriteIndex, bool flipX = false)
{
    if (!spriteRendererReady || !levelTextureReady)
        return;

    BindSceneTarget();
    glUseProgram(spriteShader);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, levelTexture);
    glUniform1i(glGetUniformLocation(spriteShader, "u_Sprite"), 0);
    glUniform2f(glGetUniformLocation(spriteShader, "u_Position"), (x - WORLD_W * .5f) * 2.0f / WORLD_W,
                (WORLD_H * .5f - y) * 2.0f / WORLD_H);
    glUniform2f(glGetUniformLocation(spriteShader, "u_Size"), width * 2.0f / WORLD_W, height * 2.0f / WORLD_H);

    // Each generated sprite has a different width; crop from its real sheet bounds,
    // rather than splitting the sheet into six equal pieces.
    const float spriteStart[] = {0.002f, 0.215f, 0.400f, 0.535f, 0.690f, 0.810f};
    const float spriteEnd[] = {0.205f, 0.380f, 0.520f, 0.675f, 0.790f, 0.995f};
    float u0 = spriteStart[spriteIndex];
    float u1 = spriteEnd[spriteIndex];
    glUniform4f(glGetUniformLocation(spriteShader, "u_UVRect"), u0, 1.0f, u1, 0.0f);
    glUniform1f(glGetUniformLocation(spriteShader, "u_FlipX"), flipX ? 1.0f : 0.0f);

    GLint position = glGetAttribLocation(spriteShader, "a_Position");
    GLint uv = glGetAttribLocation(spriteShader, "a_UV");
    glBindBuffer(GL_ARRAY_BUFFER, spriteVBO);
    glEnableVertexAttribArray(position);
    glEnableVertexAttribArray(uv);
    glVertexAttribPointer(position, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, 0);
    glVertexAttribPointer(uv, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<void*>(sizeof(float) * 2));
    PerformanceProfiler::Get().RecordDrawCall();
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(position);
    glDisableVertexAttribArray(uv);
}

void DrawBackground()
{
    if (!spriteRendererReady || !backgroundRendererReady)
        return;
    BindSceneTarget();
    glUseProgram(spriteShader);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, backgroundTexture);
    glUniform1i(glGetUniformLocation(spriteShader, "u_Sprite"), 0);
    glUniform2f(glGetUniformLocation(spriteShader, "u_Position"), 0.0f, 0.0f);
    glUniform2f(glGetUniformLocation(spriteShader, "u_Size"), 2.0f, 2.0f);
    glUniform4f(glGetUniformLocation(spriteShader, "u_UVRect"), 0.0f, 1.0f, 1.0f, 0.0f);
    glUniform1f(glGetUniformLocation(spriteShader, "u_FlipX"), 0.0f);
    GLint position = glGetAttribLocation(spriteShader, "a_Position");
    GLint uv = glGetAttribLocation(spriteShader, "a_UV");
    glBindBuffer(GL_ARRAY_BUFFER, spriteVBO);
    glEnableVertexAttribArray(position);
    glEnableVertexAttribArray(uv);
    glVertexAttribPointer(position, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, 0);
    glVertexAttribPointer(uv, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<void*>(sizeof(float) * 2));
    PerformanceProfiler::Get().RecordDrawCall();
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(position);
    glDisableVertexAttribArray(uv);
}

GLuint CompilePostProcessShader()
{
    return LoadShaderProgram("./Shaders/PostProcess.vs", "./Shaders/PostProcess.fs");
}

void InitializePostProcess()
{
    glGenFramebuffers(1, &postProcessFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, postProcessFBO);
    glGenTextures(1, &hdrSceneTexture);
    glBindTexture(GL_TEXTURE_2D, hdrSceneTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, WINDOW_W, WINDOW_H, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hdrSceneTexture, 0);
    postProcessReady = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    postProcessShader = CompilePostProcessShader();
    float screenQuad[] = {-1.f, -1.f, 0.f, 0.f, 1.f, -1.f, 1.f, 0.f, 1.f,  1.f, 1.f, 1.f,
                          -1.f, -1.f, 0.f, 0.f, 1.f, 1.f,  1.f, 1.f, -1.f, 1.f, 0.f, 1.f};
    postProcessVBO = CacheMesh("PostProcessQuad", screenQuad, sizeof(screenQuad), 6).vbo;
}

void DrawPostProcess()
{
    if (!postProcessReady)
        return;
    glUseProgram(postProcessShader);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, hdrSceneTexture);
    glUniform1i(glGetUniformLocation(postProcessShader, "u_HDRScene"), 0);
    glUniform1f(glGetUniformLocation(postProcessShader, "u_Exposure"), 1.35f);
    GLint position = glGetAttribLocation(postProcessShader, "a_Position");
    GLint uv = glGetAttribLocation(postProcessShader, "a_UV");
    glBindBuffer(GL_ARRAY_BUFFER, postProcessVBO);
    glEnableVertexAttribArray(position);
    glEnableVertexAttribArray(uv);
    glVertexAttribPointer(position, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, 0);
    glVertexAttribPointer(uv, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<void*>(sizeof(float) * 2));
    PerformanceProfiler::Get().RecordDrawCall();
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(position);
    glDisableVertexAttribArray(uv);
}

struct Fish
{
    float x, y;
    float r, g, b;
    const char* name;
};
Fish fish[3] = {{180.0f, 210.0f, 1.00f, 0.57f, 0.32f, "Clownfish"},
                {610.0f, 175.0f, 0.98f, 0.82f, 0.24f, "Sunny Tang"},
                {535.0f, 410.0f, 0.72f, 0.47f, 0.95f, "Moon Jelly"}};

void GetFishPosition(int index, float* x, float* y)
{
    float phase = static_cast<float>(index) * 1.9f;
    *x = fish[index].x + sinf(gameTimeSeconds * (0.85f + index * 0.12f) + phase) * 58.0f;
    *y = fish[index].y + sinf(gameTimeSeconds * 1.8f + phase) * 12.0f;
}

void Rect(float x, float y, float size, float r, float g, float b, float a = 1.0f)
{
    BindSceneTarget();
    // Gameplay coordinates use a top-left origin; the renderer receives
    // pixel offsets from the centre of the OpenGL viewport.
    PerformanceProfiler::Get().RecordDrawCall();
    g_Renderer->DrawSolidRect(x - WORLD_W * 0.5f, WORLD_H * 0.5f - y, 0, size, r, g, b, a);
}

void DrawText(float x, float y, const std::string& text, void* font = GLUT_BITMAP_HELVETICA_18)
{
    BindSceneTarget();
    glUseProgram(0);
    glColor3f(1.0f, 1.0f, 1.0f);
    glWindowPos2f(x * WINDOW_W / WORLD_W, WINDOW_H - y * WINDOW_H / WORLD_H);
    for (char c : text)
        glutBitmapCharacter(font, c);
}

void DrawFish(const Fish& f, bool found)
{
    if (found)
        return;
    int spriteIndex = f.name[0] == 'C' ? 1 : (f.name[0] == 'S' ? 2 : 3);
    DrawSprite(f.x, f.y, 118.0f, 122.0f, spriteIndex);
    DrawText(f.x - 42, f.y - 39, "PHOTO TARGET", GLUT_BITMAP_HELVETICA_12);
}

void DrawSubmarine()
{
    DrawSprite(playerX, playerY, 145.0f, 150.0f, 0, playerFacingRight);
}

float DistanceSquared(float x1, float y1, float x2, float y2)
{
    float dx = x1 - x2;
    float dy = y1 - y2;
    return dx * dx + dy * dy;
}

void SpawnEnemy()
{
    if (enemiesSpawned >= 12)
        return;

    const bool spawnOnLeft = enemiesSpawned % 2 == 0;
    Enemy enemy;
    enemy.x = spawnOnLeft ? 55.0f : 745.0f;
    enemy.y = 180.0f + static_cast<float>((enemiesSpawned * 73) % 320);
    enemy.health = 4.0f + enemiesSpawned * 0.45f;
    enemy.speed = 22.0f + enemiesSpawned * 1.2f;
    enemy.attackTimer = 0.0f;
    enemy.spriteIndex = enemiesSpawned % 3 == 0 ? 1 : 0;
    enemies.push_back(enemy);
    enemiesSpawned++;
}

void AddExperience(int amount)
{
    playerExperience += amount;
    while (playerExperience >= experienceToNextLevel)
    {
        playerExperience -= experienceToNextLevel;
        playerLevel++;
        experienceToNextLevel += 20;
        projectileDamage++;
        projectileCooldown = std::max(0.24f, projectileCooldown - 0.08f);
        playerMaxHealth += 15.0f;
        playerHealth = std::min(playerMaxHealth, playerHealth + 20.0f);
    }
}

void AddPickup(float x, float y, PickupType type)
{
    pickups.push_back({x, y, type});
}

void DefeatEnemy(size_t index)
{
    const Enemy defeated = enemies[index];
    AddPickup(defeated.x, defeated.y, PickupType::Soul);
    if (enemiesDefeated % 4 == 1)
        AddPickup(defeated.x + 16.0f, defeated.y, PickupType::Weapon);
    else if (enemiesDefeated % 4 == 2)
        AddPickup(defeated.x, defeated.y + 16.0f, PickupType::Health);
    else if (enemiesDefeated % 4 == 3)
        AddPickup(defeated.x - 16.0f, defeated.y, PickupType::Magnet);
    enemies.erase(enemies.begin() + index);
    enemiesDefeated++;
    if (enemiesDefeated >= 12)
        levelComplete = true;
}

void ApplyPickup(PickupType type)
{
    if (type == PickupType::Soul)
        AddExperience(12);
    else if (type == PickupType::Health)
        playerHealth = std::min(playerMaxHealth, playerHealth + 30.0f);
    else if (type == PickupType::Weapon)
        projectileDamage += 2;
    else if (type == PickupType::Magnet)
        magnetTimer = 8.0f;
}

void UpdateLevel(float elapsedSeconds)
{
    dashCooldown = std::max(0.0f, dashCooldown - elapsedSeconds);
    dashFlashTimer = std::max(0.0f, dashFlashTimer - elapsedSeconds);
    if (!levelComplete)
    {
        spawnTimer -= elapsedSeconds;
        if (spawnTimer <= 0.0f && enemies.size() < 4)
        {
            SpawnEnemy();
            spawnTimer = 1.8f;
        }
    }

    projectileTimer -= elapsedSeconds;
    if (projectileTimer <= 0.0f && !enemies.empty() && !levelComplete)
    {
        int nearestIndex = -1;
        float nearestDistance = 300.0f * 300.0f;
        for (size_t i = 0; i < enemies.size(); ++i)
        {
            float distance = DistanceSquared(playerX, playerY, enemies[i].x, enemies[i].y);
            if (distance < nearestDistance)
            {
                nearestDistance = distance;
                nearestIndex = static_cast<int>(i);
            }
        }
        if (nearestIndex >= 0)
        {
            float dx = enemies[nearestIndex].x - playerX;
            float dy = enemies[nearestIndex].y - playerY;
            float length = std::max(1.0f, sqrtf(dx * dx + dy * dy));
            projectiles.push_back(
                {playerX, playerY, dx / length * 330.0f, dy / length * 330.0f, 1.35f, projectileDamage});
            projectileTimer = projectileCooldown;
        }
    }

    for (Enemy& enemy : enemies)
    {
        float dx = playerX - enemy.x;
        float dy = playerY - enemy.y;
        float length = std::max(1.0f, sqrtf(dx * dx + dy * dy));
        if (length > 48.0f)
        {
            enemy.x += dx / length * enemy.speed * elapsedSeconds;
            enemy.y += dy / length * enemy.speed * elapsedSeconds;
        }
        else
        {
            enemy.attackTimer -= elapsedSeconds;
            if (enemy.attackTimer <= 0.0f)
            {
                playerHealth -= 8.0f;
                enemy.attackTimer = 1.15f;
            }
        }
    }

    for (Projectile& projectile : projectiles)
    {
        projectile.x += projectile.vx * elapsedSeconds;
        projectile.y += projectile.vy * elapsedSeconds;
        projectile.life -= elapsedSeconds;
        for (size_t i = 0; i < enemies.size(); ++i)
        {
            if (DistanceSquared(projectile.x, projectile.y, enemies[i].x, enemies[i].y) < 34.0f * 34.0f)
            {
                enemies[i].health -= projectile.damage;
                projectile.life = 0.0f;
                if (enemies[i].health <= 0.0f)
                    DefeatEnemy(i);
                break;
            }
        }
    }
    projectiles.erase(std::remove_if(projectiles.begin(), projectiles.end(),
                                     [](const Projectile& projectile) { return projectile.life <= 0.0f; }),
                      projectiles.end());

    magnetTimer = std::max(0.0f, magnetTimer - elapsedSeconds);
    for (size_t i = 0; i < pickups.size();)
    {
        Pickup& pickup = pickups[i];
        float dx = playerX - pickup.x;
        float dy = playerY - pickup.y;
        float length = std::max(1.0f, sqrtf(dx * dx + dy * dy));
        float pickupRange = magnetTimer > 0.0f ? 220.0f : 38.0f;
        if (length < pickupRange)
        {
            pickup.x += dx / length * (magnetTimer > 0.0f ? 260.0f : 0.0f) * elapsedSeconds;
            pickup.y += dy / length * (magnetTimer > 0.0f ? 260.0f : 0.0f) * elapsedSeconds;
        }
        if (length < 24.0f)
        {
            ApplyPickup(pickup.type);
            pickups.erase(pickups.begin() + i);
        }
        else
            ++i;
    }

    if (playerHealth <= 0.0f)
    {
        playerHealth = playerMaxHealth;
        playerX = 400.0f;
        playerY = 285.0f;
        enemies.clear();
        projectiles.clear();
    }
}

void DrawLevelEntities()
{
    for (const Pickup& pickup : pickups)
    {
        int spriteIndex = pickup.type == PickupType::Soul     ? 2
                          : pickup.type == PickupType::Health ? 3
                          : pickup.type == PickupType::Weapon ? 4
                                                              : 5;
        DrawLevelSprite(pickup.x, pickup.y, 48.0f, 56.0f, spriteIndex);
    }
    for (const Enemy& enemy : enemies)
    {
        bool faceLeft = enemy.x > playerX;
        DrawLevelSprite(enemy.x, enemy.y, 88.0f, 96.0f, enemy.spriteIndex, faceLeft);
        int healthSegments = std::max(1, static_cast<int>(ceilf(enemy.health / 2.0f)));
        for (int i = 0; i < 4; ++i)
        {
            float segmentX = enemy.x - 14.0f + i * 9.0f;
            Rect(segmentX, enemy.y - 55.0f, 6.0f, i < healthSegments ? .94f : .16f, i < healthSegments ? .28f : .12f,
                 i < healthSegments ? .35f : .20f);
        }
    }
    for (const Projectile& projectile : projectiles)
        Rect(projectile.x, projectile.y, 11.0f, 1.0f, .85f, .30f);
}

void MovePlayer(float directionX, float directionY)
{
    const float baseMoveDistance = 24.0f;
    playerX += directionX * baseMoveDistance;
    playerY += directionY * baseMoveDistance;

    const bool shiftHeld = (glutGetModifiers() & GLUT_ACTIVE_SHIFT) != 0;
    if (shiftHeld && dashCooldown <= 0.0f)
    {
        const float dashDistance = 92.0f;
        playerX += directionX * dashDistance;
        playerY += directionY * dashDistance;
        dashCooldown = 1.15f;
        dashFlashTimer = 0.18f;
    }
}

void DrawCoral(float x, float y, float r, float g, float b)
{
    Rect(x, y, 28, r, g, b);
    Rect(x - 17, y + 24, 13, r, g, b);
    Rect(x + 17, y + 28, 13, r, g, b);
    Rect(x - 26, y + 42, 8, r, g, b);
    Rect(x + 26, y + 48, 8, r, g, b);
}

void DrawWaterAnimation()
{
    // Small drifting particles make the water feel alive without hiding targets.
    for (int i = 0; i < 14; ++i)
    {
        float phase = static_cast<float>(i) * 0.83f;
        float x = fmodf(36.0f + i * 57.0f + gameTimeSeconds * (14.0f + i % 3 * 5.0f), 730.0f) + 30.0f;
        float y = 180.0f + (i % 7) * 52.0f + sinf(gameTimeSeconds * 1.5f + phase) * 16.0f;
        Rect(x, y, 5.0f, .62f, .92f, 1.0f, .55f);
    }
    for (int i = 0; i < 5; ++i)
    {
        float x = 110.0f + i * 150.0f + sinf(gameTimeSeconds + i) * 18.0f;
        float y = 510.0f - fmodf(gameTimeSeconds * 28.0f + i * 91.0f, 260.0f);
        Rect(x, y, 8.0f, .72f, .96f, 1.0f, .70f);
    }
}

void SavePrototypePreview()
{
    if (screenshotSaved || gameTimeSeconds < 3.0f)
        return;
    std::vector<unsigned char> pixels(WINDOW_W * WINDOW_H * 3);
    glReadPixels(0, 0, WINDOW_W, WINDOW_H, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    // Save a standard 24-bit BMP so the rendered prototype can be reviewed easily.
    const unsigned int pixelBytes = WINDOW_W * WINDOW_H * 3;
    const unsigned int fileSize = 54 + pixelBytes;
    unsigned char header[54] = {'B', 'M', 0,  0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                1,   0,   24, 0, 0, 0, 0, 0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    memcpy(header + 2, &fileSize, 4);
    const int imageWidth = WINDOW_W;
    const int imageHeight = WINDOW_H;
    memcpy(header + 18, &imageWidth, 4);
    memcpy(header + 22, &imageHeight, 4);
    memcpy(header + 34, &pixelBytes, 4);
    std::ofstream preview("prototype_preview.bmp", std::ios::binary);
    preview.write(reinterpret_cast<const char*>(header), sizeof(header));
    for (unsigned int i = 0; i < pixelBytes; i += 3)
    {
        preview.put(pixels[i + 2]);
        preview.put(pixels[i + 1]);
        preview.put(pixels[i]);
    }
    screenshotSaved = true;
}

void DrawPlayerActor(const Transform2D&)
{
    DrawSubmarine();
    if (dashFlashTimer > 0.0f)
    {
        Rect(playerX - (playerFacingRight ? 68.0f : -68.0f), playerY, 20.0f, .55f, .95f, 1.0f, .70f);
        Rect(playerX - (playerFacingRight ? 92.0f : -92.0f), playerY, 12.0f, .55f, .95f, 1.0f, .50f);
    }
}

void DrawPhotoEffectActor(const Transform2D&)
{
    if (photoFlashRemaining <= 0.0f)
        return;
    Rect(400, 300, 800, 1.0f, 1.0f, 1.0f, 0.20f);
    Rect(playerX - 48, playerY - 48, 12, 1.0f, 1.0f, 1.0f);
    Rect(playerX + 48, playerY - 48, 12, 1.0f, 1.0f, 1.0f);
    Rect(playerX - 48, playerY + 48, 12, 1.0f, 1.0f, 1.0f);
    Rect(playerX + 48, playerY + 48, 12, 1.0f, 1.0f, 1.0f);
    DrawText(playerX - 78, playerY - 76, "CLICK! " + lastDiscovery + " SAVED", GLUT_BITMAP_HELVETICA_12);
}

void DrawHudActor(const Transform2D&)
{
    for (int i = 0; i < 10; ++i)
    {
        float fill = playerHealth / playerMaxHealth * 10.0f;
        float segmentX = 34.0f + static_cast<float>(i) * 22.0f;
        Rect(segmentX, 132.0f, 16.0f, i < fill ? .98f : .08f, i < fill ? .34f : .19f,
             i < fill ? .40f : .28f);
    }
    for (int i = 0; i < 10; ++i)
    {
        float fill = static_cast<float>(playerExperience) / experienceToNextLevel * 10.0f;
        float segmentX = 34.0f + static_cast<float>(i) * 22.0f;
        Rect(segmentX, 154.0f, 16.0f, i < fill ? .98f : .08f, i < fill ? .82f : .19f,
             i < fill ? .26f : .28f);
    }
    std::ostringstream hud;
    hud << "HP " << static_cast<int>(playerHealth) << "/" << static_cast<int>(playerMaxHealth) << "  LV." << playerLevel
        << "  XP " << playerExperience << "/" << experienceToNextLevel;
    DrawText(24, 40, "LEVEL 1 - CORAL FARMING GROUNDS", GLUT_BITMAP_HELVETICA_18);
    DrawText(24, 68, hud.str(), GLUT_BITMAP_HELVETICA_12);
    DrawText(24, 94, "MOVE: WASD / ARROWS    DASH: SHIFT + MOVE    AUTO AIM: ACTIVE", GLUT_BITMAP_HELVETICA_12);
    std::ostringstream progress;
    progress << "DEFEATED " << enemiesDefeated << "/12    DMG " << projectileDamage << "    FIRE " << projectileCooldown
             << "s";
    DrawText(24, 181, progress.str(), GLUT_BITMAP_HELVETICA_12);
    if (magnetTimer > 0.0f)
        DrawText(24, 204, "MAGNET ACTIVE", GLUT_BITMAP_HELVETICA_12);
    DrawText(24, 227, dashCooldown <= 0.0f ? "DASH READY" : "DASH RECHARGING", GLUT_BITMAP_HELVETICA_12);
    if (levelComplete)
        DrawText(265, 145, "LEVEL 1 COMPLETE! FARMING MASTERED", GLUT_BITMAP_HELVETICA_18);
}

void InitializeSceneGraph()
{
    g_SceneGraph.reset(new SceneGraph());

    Actor& world = g_SceneGraph->AddActor(std::unique_ptr<Actor>(new CallbackActor(
        "World", [](float elapsedSeconds) { UpdateLevel(elapsedSeconds); })));
    g_SceneGraph->AddActor(std::unique_ptr<Actor>(new CallbackActor(
                               "Background", CallbackActor::UpdateCallback(),
                               [](const Transform2D&) { DrawBackground(); })),
                           &world);
    g_SceneGraph->AddActor(std::unique_ptr<Actor>(new CallbackActor(
                               "LevelEntities", CallbackActor::UpdateCallback(),
                               [](const Transform2D&) { DrawLevelEntities(); })),
                           &world);
    g_SceneGraph->AddActor(std::unique_ptr<Actor>(new CallbackActor(
                               "Player", CallbackActor::UpdateCallback(), DrawPlayerActor)),
                           &world);
    g_SceneGraph->AddActor(std::unique_ptr<Actor>(new CallbackActor(
                               "PhotoEffect", CallbackActor::UpdateCallback(), DrawPhotoEffectActor)),
                           &world);

    Actor& overlay = g_SceneGraph->AddActor(std::unique_ptr<Actor>(new Actor("Overlay")));
    g_SceneGraph->AddActor(std::unique_ptr<Actor>(new CallbackActor(
                               "HUD", CallbackActor::UpdateCallback(), DrawHudActor)),
                           &overlay);
}

void RenderScene(void)
{
    PerformanceProfiler::Get().BeginFrame();
    renderingSceneToHDR = true;
    BindSceneTarget();
    glClearColor(0.04f, 0.25f, 0.44f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (g_SceneGraph)
        g_SceneGraph->Render();
    renderingSceneToHDR = false;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    DrawPostProcess();
    SavePrototypePreview();

    glutSwapBuffers();
    PerformanceProfiler::Get().EndFrame();
}

void Idle(void)
{
    int now = glutGet(GLUT_ELAPSED_TIME);
    if (lastTick != 0)
    {
        float elapsedSeconds = (now - lastTick) * 0.001f;
        gameTimeSeconds += elapsedSeconds;
        if (g_SceneGraph)
            g_SceneGraph->Update(elapsedSeconds);
        photoFlashRemaining -= elapsedSeconds;
        if (photoFlashRemaining < 0.0f)
            photoFlashRemaining = 0.0f;
    }
    lastTick = now;
    RenderScene();
}

void MouseInput(int button, int state, int x, int y)
{
    RenderScene();
}

void KeyInput(unsigned char key, int x, int y)
{
    if (key == 'w' || key == 'W')
        MovePlayer(0.0f, -1.0f);
    if (key == 's' || key == 'S')
        MovePlayer(0.0f, 1.0f);
    if (key == 'a' || key == 'A')
    {
        MovePlayer(-1.0f, 0.0f);
        playerFacingRight = false;
    }
    if (key == 'd' || key == 'D')
    {
        MovePlayer(1.0f, 0.0f);
        playerFacingRight = true;
    }
    if (key == 27)
        exit(0);
    if (playerX < 35)
        playerX = 35;
    if (playerX > 765)
        playerX = 765;
    if (playerY < 135)
        playerY = 135;
    if (playerY > 535)
        playerY = 535;
}

void SpecialKeyInput(int key, int x, int y)
{
    if (key == GLUT_KEY_UP)
        KeyInput('w', x, y);
    if (key == GLUT_KEY_DOWN)
        KeyInput('s', x, y);
    if (key == GLUT_KEY_LEFT)
        KeyInput('a', x, y);
    if (key == GLUT_KEY_RIGHT)
        KeyInput('d', x, y);
}

int RunGame(int argc, char** argv)
{
    // Initialize GL things
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DEPTH | GLUT_DOUBLE | GLUT_RGBA);
    glutInitWindowPosition(0, 0);
    glutInitWindowSize(WINDOW_W, WINDOW_H);
    glutCreateWindow("Moa's Little Sea Adventure");

    glewInit();
    if (glewIsSupported("GL_VERSION_3_0"))
    {
        std::cout << " GLEW Version is 3.0\n ";
    }
    else
    {
        std::cout << "GLEW 3.0 not supported\n ";
    }

    // Initialize Renderer
    g_Renderer = new Renderer(static_cast<int>(WORLD_W), static_cast<int>(WORLD_H));
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    InitializeSpriteRenderer();
    InitializePostProcess();
    InitializeSceneGraph();
    if (!g_Renderer->IsInitialized())
    {
        std::cout << "Renderer could not be initialized.. \n";
    }

    glutDisplayFunc(RenderScene);
    glutIdleFunc(Idle);
    glutKeyboardFunc(KeyInput);
    glutMouseFunc(MouseInput);
    glutSpecialFunc(SpecialKeyInput);

    glutMainLoop();

    delete g_Renderer;

    return 0;
}
