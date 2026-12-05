
// DeltaRescue - Chapter 1: Before the Flood (a peaceful riverside village)
//
// Controls
//   Left mouse drag ... orbit camera        Mouse wheel ... zoom
//   W A S D ........... move over the village (Shift = faster)
//   Q / E ............. lower / raise the camera target
//   Arrow keys ........ orbit camera        C ... toggle cinematic orbit
//   R ................. reset camera        Esc ... quit
//   M ................. mute / unmute the village sound

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <unordered_map>
#include <cmath>
#include <stdexcept>

#define GLFW_INCLUDE_NONE
#include <glad/gl.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "audio.h"

static const float PI = 3.14159265f;

// Material ids understood by shaders/basic.frag
enum Material
{
    MAT_FLAT = 0, MAT_WATER, MAT_GROUND, MAT_CROP, MAT_DIRT,
    MAT_TIN, MAT_GLASS, MAT_MUD, MAT_WOOD, MAT_LEAF, MAT_FABRIC, MAT_PLASTER
};

// Read shader files
std::string readFile(const std::string& path)
{
    std::ifstream file(path);

    if (!file)
    {
        throw std::runtime_error("Cannot open shader: " + path);
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

// Compile a shader
GLuint compileShader(GLenum type, const std::string& source)
{
    GLuint shader = glCreateShader(type);

    const char* code = source.c_str();
    glShaderSource(shader, 1, &code, nullptr);
    glCompileShader(shader);

    GLint success;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);

    if (!success)
    {
        char log[2048];
        glGetShaderInfoLog(shader, 2048, nullptr, log);
        std::cerr << "Shader error: " << log << '\n';
    }

    return shader;
}

// Create shader program from a vertex + fragment file
GLuint createShaderProgram(const std::string& vertPath,
                           const std::string& fragPath)
{
    GLuint vertex   = compileShader(GL_VERTEX_SHADER,   readFile(vertPath));
    GLuint fragment = compileShader(GL_FRAGMENT_SHADER, readFile(fragPath));

    GLuint program = glCreateProgram();

    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);

    GLint success;
    glGetProgramiv(program, GL_LINK_STATUS, &success);

    if (!success)
    {
        char log[2048];
        glGetProgramInfoLog(program, 2048, nullptr, log);
        std::cerr << "Program linking error: " << log << '\n';
    }

    glDeleteShader(vertex);
    glDeleteShader(fragment);

    return program;
}

// The main scene shader (original entry point kept)
GLuint createShaderProgram()
{
    return createShaderProgram("shaders/basic.vert", "shaders/basic.frag");
}

// Cached uniform lookup (the scene issues thousands of draw calls)
GLint uloc(GLuint program, const char* name)
{
    static std::unordered_map<GLuint,
        std::unordered_map<std::string, GLint>> cache;

    auto& m = cache[program];
    auto it = m.find(name);
    if (it != m.end()) return it->second;

    GLint l = glGetUniformLocation(program, name);
    m[name] = l;
    return l;
}

// ---------------------------------------------------------------- meshes
// Every mesh is interleaved: position (3) + normal (3)
struct Mesh
{
    GLuint vao = 0, vbo = 0, ebo = 0;
    GLsizei count = 0;
};

Mesh uploadMesh(const std::vector<float>& v, const std::vector<unsigned>& idx)
{
    Mesh m;
    m.count = static_cast<GLsizei>(idx.size());

    glGenVertexArrays(1, &m.vao);
    glGenBuffers(1, &m.vbo);
    glGenBuffers(1, &m.ebo);

    glBindVertexArray(m.vao);

    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(float),
                 v.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(unsigned),
                 idx.data(), GL_STATIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                          6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE,
                          6 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glBindVertexArray(0);
    return m;
}

static void pushVertex(std::vector<float>& v, glm::vec3 p, glm::vec3 n)
{
    v.insert(v.end(), { p.x, p.y, p.z, n.x, n.y, n.z });
}

// Unit cube (flat-shaded normals)
Mesh cubeMesh;

void createCube()
{
    std::vector<float> v;
    std::vector<unsigned> idx;

    const glm::vec3 normals[6] = {
        { 1,0,0}, {-1,0,0}, {0, 1,0}, {0,-1,0}, {0,0, 1}, {0,0,-1}
    };

    for (int f = 0; f < 6; f++)
    {
        glm::vec3 n = normals[f];
        glm::vec3 u = (std::fabs(n.y) > 0.5f) ? glm::vec3(1,0,0)
                                               : glm::vec3(0,1,0);
        glm::vec3 w = glm::cross(n, u);

        unsigned base = static_cast<unsigned>(v.size() / 6);

        pushVertex(v, n * 0.5f - u * 0.5f - w * 0.5f, n);
        pushVertex(v, n * 0.5f + u * 0.5f - w * 0.5f, n);
        pushVertex(v, n * 0.5f + u * 0.5f + w * 0.5f, n);
        pushVertex(v, n * 0.5f - u * 0.5f + w * 0.5f, n);

        idx.insert(idx.end(), { base, base+1, base+2, base+2, base+3, base });
    }

    cubeMesh = uploadMesh(v, idx);
}

// Gable roof: first 12 indices = the two slopes, last 6 = the gable ends
Mesh roofMesh;

void createRoofMesh()
{
    std::vector<float> v;

    glm::vec3 nl = glm::normalize(glm::vec3(-0.9f, 1.35f, 0.0f));
    glm::vec3 nr = glm::normalize(glm::vec3( 0.9f, 1.35f, 0.0f));

    // Left slope
    pushVertex(v, {-1.35f, 0.0f,  1.30f}, nl);
    pushVertex(v, { 0.00f, 0.9f,  1.30f}, nl);
    pushVertex(v, { 0.00f, 0.9f, -1.30f}, nl);
    pushVertex(v, {-1.35f, 0.0f, -1.30f}, nl);

    // Right slope
    pushVertex(v, { 0.00f, 0.9f,  1.30f}, nr);
    pushVertex(v, { 1.35f, 0.0f,  1.30f}, nr);
    pushVertex(v, { 1.35f, 0.0f, -1.30f}, nr);
    pushVertex(v, { 0.00f, 0.9f, -1.30f}, nr);

    // Front gable
    pushVertex(v, {-1.35f, 0.0f, 1.30f}, {0,0,1});
    pushVertex(v, { 0.00f, 0.9f, 1.30f}, {0,0,1});
    pushVertex(v, { 1.35f, 0.0f, 1.30f}, {0,0,1});

    // Back gable
    pushVertex(v, {-1.35f, 0.0f, -1.30f}, {0,0,-1});
    pushVertex(v, { 1.35f, 0.0f, -1.30f}, {0,0,-1});
    pushVertex(v, { 0.00f, 0.9f, -1.30f}, {0,0,-1});

    std::vector<unsigned> idx = {
        0, 1, 2,  2, 3, 0,
        4, 5, 6,  6, 7, 4,
        8, 9, 10,
        11, 12, 13
    };

    roofMesh = uploadMesh(v, idx);
}

// Unit sphere (diameter 1)
Mesh sphereMesh;

void createSphere()
{
    const int rings = 16, sectors = 28;
    std::vector<float> v;
    std::vector<unsigned> idx;

    for (int r = 0; r <= rings; r++)
    {
        float phi = PI * r / rings;
        for (int s = 0; s <= sectors; s++)
        {
            float th = 2.0f * PI * s / sectors;
            glm::vec3 n(std::sin(phi) * std::cos(th), std::cos(phi),
                        std::sin(phi) * std::sin(th));
            pushVertex(v, n * 0.5f, n);
        }
    }

    for (int r = 0; r < rings; r++)
        for (int s = 0; s < sectors; s++)
        {
            unsigned a = r * (sectors + 1) + s;
            unsigned b = a + sectors + 1;
            idx.insert(idx.end(), { a, b, a+1, a+1, b, b+1 });
        }

    sphereMesh = uploadMesh(v, idx);
}

// Unit cylinder (diameter 1, height 1, centred) and cone (base y=-0.5, tip y=+0.5)
Mesh cylinderMesh, coneMesh;

void createCylinderAndCone()
{
    const int seg = 36;

    // Cylinder
    {
        std::vector<float> v;
        std::vector<unsigned> idx;

        for (int i = 0; i <= seg; i++)
        {
            float a = 2.0f * PI * i / seg;
            glm::vec3 n(std::cos(a), 0, std::sin(a));
            pushVertex(v, n * 0.5f + glm::vec3(0, -0.5f, 0), n);
            pushVertex(v, n * 0.5f + glm::vec3(0,  0.5f, 0), n);
        }
        for (int i = 0; i < seg; i++)
        {
            unsigned a = i * 2;
            idx.insert(idx.end(), { a, a+1, a+2, a+2, a+1, a+3 });
        }

        // Caps
        for (int cap = 0; cap < 2; cap++)
        {
            float y = cap ? 0.5f : -0.5f;
            glm::vec3 n(0, cap ? 1.0f : -1.0f, 0);
            unsigned c = static_cast<unsigned>(v.size() / 6);
            pushVertex(v, {0, y, 0}, n);
            for (int i = 0; i <= seg; i++)
            {
                float a = 2.0f * PI * i / seg;
                pushVertex(v, {0.5f * std::cos(a), y, 0.5f * std::sin(a)}, n);
            }
            for (int i = 0; i < seg; i++)
                idx.insert(idx.end(), { c, c + 1 + i, c + 2 + i });
        }

        cylinderMesh = uploadMesh(v, idx);
    }

    // Cone
    {
        std::vector<float> v;
        std::vector<unsigned> idx;

        for (int i = 0; i <= seg; i++)
        {
            float a = 2.0f * PI * i / seg;
            glm::vec3 n = glm::normalize(glm::vec3(std::cos(a), 0.5f, std::sin(a)));
            pushVertex(v, {0.5f * std::cos(a), -0.5f, 0.5f * std::sin(a)}, n);
            pushVertex(v, {0.0f, 0.5f, 0.0f}, n);
        }
        for (int i = 0; i < seg; i++)
        {
            unsigned a = i * 2;
            idx.insert(idx.end(), { a, a+1, a+2 });
        }

        unsigned c = static_cast<unsigned>(v.size() / 6);
        pushVertex(v, {0, -0.5f, 0}, {0,-1,0});
        for (int i = 0; i <= seg; i++)
        {
            float a = 2.0f * PI * i / seg;
            pushVertex(v, {0.5f * std::cos(a), -0.5f, 0.5f * std::sin(a)}, {0,-1,0});
        }
        for (int i = 0; i < seg; i++)
            idx.insert(idx.end(), { c, c + 1 + i, c + 2 + i });

        coneMesh = uploadMesh(v, idx);
    }
}

// ---------------------------------------------------------------- draw helpers
glm::vec4 g_waterInfo(0, 0, 1, 0);   // x, z, radius/half-width, (unused)
float     g_waterKind = 0.0f;        // 0 river, 1 pond
glm::vec3 g_camPos(0.0f);            // used to skip scenery right at the lens

// Draw any mesh with a full model matrix
void drawMeshM(const Mesh& mesh,
               GLuint shader,
               const glm::mat4& view,
               const glm::mat4& projection,
               const glm::mat4& model,
               glm::vec3 color,
               int material,
               float time)
{
    glUniformMatrix4fv(uloc(shader, "model"),      1, GL_FALSE, glm::value_ptr(model));
    glUniformMatrix4fv(uloc(shader, "view"),       1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(uloc(shader, "projection"), 1, GL_FALSE, glm::value_ptr(projection));

    glUniform3fv(uloc(shader, "objectColor"), 1, glm::value_ptr(color));
    glUniform1f (uloc(shader, "time"), time);
    glUniform1i (uloc(shader, "material"), material);
    glUniform4fv(uloc(shader, "waterInfo"), 1, glm::value_ptr(g_waterInfo));
    glUniform1f (uloc(shader, "waterKind"), g_waterKind);

    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES, mesh.count, GL_UNSIGNED_INT, nullptr);
}

// Draw a scaled and positioned cube (original signature kept)
void drawCube(
    GLuint shader,
    const glm::mat4& view,
    const glm::mat4& projection,
    glm::vec3 position,
    glm::vec3 scale,
    glm::vec3 color,
    glm::vec3 rotation = glm::vec3(0.0f),
    bool animatedWater = false,
    float time = 0.0f,
    int material = MAT_FLAT)
{
    glm::mat4 model(1.0f);

    model = glm::translate(model, position);

    model = glm::rotate(model, glm::radians(rotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
    model = glm::rotate(model, glm::radians(rotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
    model = glm::rotate(model, glm::radians(rotation.z), glm::vec3(0.0f, 0.0f, 1.0f));

    model = glm::scale(model, scale);

    drawMeshM(cubeMesh, shader, view, projection, model, color,
              animatedWater ? MAT_WATER : material, time);
}

// Shorthand used by the hierarchical models (people, boats, trees, birds)
struct RenderCtx
{
    GLuint shader;
    glm::mat4 view, proj;
    float time;
    bool shadowPass;
};

static glm::mat4 tr(float x, float y, float z) { return glm::translate(glm::mat4(1.0f), {x, y, z}); }
static glm::mat4 tr(glm::vec3 p)               { return glm::translate(glm::mat4(1.0f), p); }
static glm::mat4 sc(float x, float y, float z) { return glm::scale(glm::mat4(1.0f), {x, y, z}); }
static glm::mat4 sc(float s)                   { return glm::scale(glm::mat4(1.0f), {s, s, s}); }
static glm::mat4 rx(float d) { return glm::rotate(glm::mat4(1.0f), glm::radians(d), {1,0,0}); }
static glm::mat4 ry(float d) { return glm::rotate(glm::mat4(1.0f), glm::radians(d), {0,1,0}); }
static glm::mat4 rz(float d) { return glm::rotate(glm::mat4(1.0f), glm::radians(d), {0,0,1}); }

static void box (const RenderCtx& c, const glm::mat4& m, glm::vec3 col, int mat = MAT_FLAT)
{ drawMeshM(cubeMesh,     c.shader, c.view, c.proj, m, col, mat, c.time); }
static void ball(const RenderCtx& c, const glm::mat4& m, glm::vec3 col, int mat = MAT_FLAT)
{ drawMeshM(sphereMesh,   c.shader, c.view, c.proj, m, col, mat, c.time); }
static void cyl (const RenderCtx& c, const glm::mat4& m, glm::vec3 col, int mat = MAT_FLAT)
{ drawMeshM(cylinderMesh, c.shader, c.view, c.proj, m, col, mat, c.time); }
static void cone(const RenderCtx& c, const glm::mat4& m, glm::vec3 col, int mat = MAT_FLAT)
{ drawMeshM(coneMesh,     c.shader, c.view, c.proj, m, col, mat, c.time); }

// Deterministic pseudo-random number in [0,1)
static float rnd(int n)
{
    float s = std::sin(n * 127.1f + 311.7f) * 43758.5453f;
    return s - std::floor(s);
}

// ---------------------------------------------------------------- houses
// Roof: tin sheets with an underside lip. `base` carries position + yaw.
void drawGableRoof(
    GLuint shader,
    const glm::mat4& view,
    const glm::mat4& projection,
    const glm::mat4& base)
{
    glm::mat4 model = base * tr(0.0f, 1.55f, 0.0f);

    glUniformMatrix4fv(uloc(shader, "view"),       1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(uloc(shader, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
    glUniform1f(uloc(shader, "time"), 0.0f);

    auto set = [&](const glm::mat4& m, glm::vec3 col, int mat)
    {
        glUniformMatrix4fv(uloc(shader, "model"), 1, GL_FALSE, glm::value_ptr(m));
        glUniform3fv(uloc(shader, "objectColor"), 1, glm::value_ptr(col));
        glUniform1i(uloc(shader, "material"), mat);
    };

    glBindVertexArray(roofMesh.vao);

    // Thin underside so the roof reads as a sheet with thickness
    set(model * tr(0.0f, -0.07f, 0.0f) * sc(0.99f, 1.0f, 0.99f),
        {0.14f, 0.07f, 0.04f}, MAT_FLAT);
    glDrawElements(GL_TRIANGLES, 12, GL_UNSIGNED_INT, nullptr);

    // Roof: reddish-brown tin
    set(model, {0.48f, 0.19f, 0.10f}, MAT_TIN);
    glDrawElements(GL_TRIANGLES, 12, GL_UNSIGNED_INT, nullptr);

    // Gable ends: match the house walls
    set(model, {0.76f, 0.57f, 0.36f}, MAT_MUD);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT,
                   (void*)(12 * sizeof(unsigned int)));

    glBindVertexArray(0);
}

void drawHouse(
    GLuint shader,
    const glm::mat4& view,
    const glm::mat4& projection,
    glm::vec3 position,
    float time,
    float yaw = 0.0f)
{
    RenderCtx c{shader, view, projection, time, false};
    glm::mat4 B = tr(position) * ry(yaw) * sc(1.4f);   // village houses are roomy

    const glm::vec3 mud(0.76f, 0.57f, 0.36f);
    const glm::vec3 wood(0.48f, 0.31f, 0.16f);
    const glm::vec3 darkWood(0.30f, 0.13f, 0.06f);

    // Raised mud plinth (keeps the house above monsoon puddles)
    box(c, B * tr(0.0f, 0.07f, 0.0f) * sc(2.35f, 0.16f, 2.35f), {0.52f, 0.40f, 0.26f}, MAT_MUD);

    // Swept dirt yard in front of the veranda
    box(c, B * tr(0.0f, -0.025f, 2.25f) * sc(3.0f, 0.03f, 1.0f), {0.62f, 0.50f, 0.35f}, MAT_DIRT);

    // Main mud-colored walls
    box(c, B * tr(0.0f, 0.8f, 0.0f) * sc(2.0f, 1.6f, 2.0f), mud, MAT_MUD);

    // Connected triangular roof
    drawGableRoof(shader, view, projection, B);

    // Roof ridge cap
    box(c, B * tr(0.0f, 2.50f, 0.0f) * sc(0.16f, 0.10f, 2.75f), {0.30f, 0.12f, 0.06f}, MAT_TIN);

    // Front wooden veranda floor
    box(c, B * tr(0.0f, 0.12f, 1.45f) * sc(2.7f, 0.20f, 0.9f), wood, MAT_WOOD);

    // Veranda lean-to roof (slopes slightly forward)
    box(c, B * tr(0.0f, 1.64f, 1.55f) * rx(7.0f) * sc(2.9f, 0.06f, 1.05f), {0.48f, 0.19f, 0.10f}, MAT_TIN);

    // Veranda support pillars
    for (float x : {-1.05f, 1.05f})
        box(c, B * tr(x, 0.85f, 1.65f) * sc(0.12f, 1.45f, 0.12f), {0.35f, 0.20f, 0.10f}, MAT_WOOD);

    // Veranda step
    box(c, B * tr(0.0f, 0.05f, 2.0f) * sc(0.9f, 0.10f, 0.35f), {0.52f, 0.40f, 0.26f}, MAT_MUD);

    // Door frame + main wooden door
    box(c, B * tr(0.0f, 0.59f, 1.012f) * sc(0.64f, 1.18f, 0.05f), {0.22f, 0.10f, 0.05f}, MAT_WOOD);
    box(c, B * tr(0.0f, 0.55f, 1.030f) * sc(0.48f, 1.05f, 0.07f), darkWood, MAT_WOOD);

    // Door handle
    box(c, B * tr(0.16f, 0.55f, 1.075f) * sc(0.05f, 0.08f, 0.025f), {0.85f, 0.65f, 0.18f});

    // Two blue windows with bars and open shutters
    for (float x : {-0.68f, 0.68f})
    {
        box(c, B * tr(x, 1.05f, 1.035f) * sc(0.48f, 0.52f, 0.10f), {0.28f, 0.16f, 0.08f}, MAT_WOOD);

        // Window glass
        box(c, B * tr(x, 1.05f, 1.095f) * sc(0.35f, 0.39f, 0.025f), {0.25f, 0.55f, 0.72f}, MAT_GLASS);

        // Window bars
        box(c, B * tr(x, 1.05f, 1.115f) * sc(0.025f, 0.39f, 0.02f), {0.22f, 0.12f, 0.06f});
        box(c, B * tr(x, 1.05f, 1.115f) * sc(0.35f, 0.025f, 0.02f), {0.22f, 0.12f, 0.06f});

        // Painted shutters swung open
        for (float s : {-1.0f, 1.0f})
            box(c, B * tr(x + s * 0.30f, 1.05f, 1.15f) * ry(-s * 50.0f) * sc(0.20f, 0.50f, 0.03f),
                {0.30f, 0.60f, 0.62f}, MAT_WOOD);
    }

    // Clay water pots on the veranda
    for (float x : {-0.95f, -0.62f})
        cyl(c, B * tr(x, 0.40f, 1.70f) * sc(0.22f, 0.30f, 0.22f), {0.62f, 0.30f, 0.18f});
}

// Masonry house (dalan): plastered walls, flat roof with parapet, painted trim.
// `annex` adds a side room, `upper` adds a small room on the roof, and every
// dalan carries the usual black water tank on the roof.
void drawDalan(
    GLuint shader,
    const glm::mat4& view,
    const glm::mat4& projection,
    glm::vec3 position,
    float time,
    float yaw,
    glm::vec3 wall,
    glm::vec3 trim,
    bool annex,
    bool upper)
{
    RenderCtx c{shader, view, projection, time, false};
    glm::mat4 B = tr(position) * ry(yaw);

    const glm::vec3 shutter(0.50f, 0.24f, 0.10f);
    const glm::vec3 dark(0.26f, 0.13f, 0.07f);
    const glm::vec3 barCol(0.18f, 0.10f, 0.06f);

    // Plinth and swept yard in front
    box(c, B * tr(0.0f, 0.12f, 0.0f) * sc(4.3f, 0.24f, 3.3f), trim * 0.9f, MAT_PLASTER);
    box(c, B * tr(0.0f, -0.025f, 2.95f) * sc(4.2f, 0.03f, 1.9f), {0.62f, 0.50f, 0.35f}, MAT_DIRT);

    // Main body
    box(c, B * tr(0.0f, 1.44f, 0.0f) * sc(3.8f, 2.4f, 2.8f), wall, MAT_PLASTER);

    // Cornice, roof slab and parapet
    box(c, B * tr(0.0f, 2.60f, 0.0f) * sc(4.0f, 0.16f, 3.0f), trim, MAT_PLASTER);
    box(c, B * tr(0.0f, 2.74f, 0.0f) * sc(3.9f, 0.12f, 2.9f), trim * 0.85f, MAT_PLASTER);
    for (float sgn : {-1.0f, 1.0f})
    {
        box(c, B * tr(0.0f, 2.91f, sgn * 1.40f) * sc(3.9f, 0.22f, 0.12f), wall * 0.95f, MAT_PLASTER);
        box(c, B * tr(sgn * 1.89f, 2.91f, 0.0f) * sc(0.12f, 0.22f, 2.9f), wall * 0.95f, MAT_PLASTER);
    }

    // Rooftop water tank
    cyl(c, B * tr(1.15f, 3.28f, 0.55f) * sc(0.85f, 0.70f, 0.85f), {0.12f, 0.13f, 0.15f});
    cyl(c, B * tr(1.15f, 3.66f, 0.55f) * sc(0.30f, 0.10f, 0.30f), {0.10f, 0.10f, 0.12f});

    // Small room on the roof
    if (upper)
    {
        box(c, B * tr(-0.85f, 3.50f, -0.20f) * sc(1.7f, 1.3f, 1.6f), wall, MAT_PLASTER);
        box(c, B * tr(-0.85f, 4.20f, -0.20f) * sc(1.9f, 0.12f, 1.8f), trim, MAT_PLASTER);
        box(c, B * tr(-0.85f, 3.50f, 0.62f) * sc(0.62f, 0.70f, 0.06f), dark, MAT_WOOD);
        box(c, B * tr(-0.85f, 3.50f, 0.66f) * sc(0.48f, 0.56f, 0.03f), {0.25f, 0.55f, 0.72f}, MAT_GLASS);
    }

    // Side room
    if (annex)
    {
        glm::vec3 wall2(0.82f, 0.62f, 0.20f);
        box(c, B * tr(2.7f, 1.19f, -0.35f) * sc(1.7f, 2.0f, 2.1f), wall2, MAT_PLASTER);
        box(c, B * tr(2.7f, 2.27f, -0.35f) * sc(1.85f, 0.14f, 2.25f), trim, MAT_PLASTER);
        box(c, B * tr(2.7f, 1.45f, 0.72f) * sc(0.66f, 0.78f, 0.06f), dark, MAT_WOOD);
        box(c, B * tr(2.7f, 1.45f, 0.76f) * sc(0.52f, 0.64f, 0.03f), {0.25f, 0.55f, 0.72f}, MAT_GLASS);
    }

    // Double wooden door with a painted lintel
    box(c, B * tr(0.0f, 1.20f, 1.405f) * sc(1.10f, 1.90f, 0.08f), dark, MAT_WOOD);
    for (float sgn : {-1.0f, 1.0f})
    {
        box(c, B * tr(sgn * 0.25f, 1.15f, 1.45f) * sc(0.46f, 1.72f, 0.05f), shutter, MAT_WOOD);
        box(c, B * tr(sgn * 0.25f, 1.45f, 1.48f) * sc(0.32f, 0.50f, 0.02f), shutter * 0.75f, MAT_WOOD);
        box(c, B * tr(sgn * 0.25f, 0.85f, 1.48f) * sc(0.32f, 0.50f, 0.02f), shutter * 0.75f, MAT_WOOD);
    }
    box(c, B * tr(0.0f, 2.25f, 1.43f) * sc(1.40f, 0.14f, 0.14f), trim, MAT_PLASTER);

    // Two windows with sills, bars and open shutters
    for (float x : {-1.25f, 1.25f})
    {
        box(c, B * tr(x, 1.12f, 1.45f) * sc(0.84f, 0.08f, 0.18f), trim, MAT_PLASTER);
        box(c, B * tr(x, 1.62f, 1.41f) * sc(0.74f, 0.84f, 0.07f), dark, MAT_WOOD);
        box(c, B * tr(x, 1.62f, 1.45f) * sc(0.60f, 0.70f, 0.03f), {0.25f, 0.55f, 0.72f}, MAT_GLASS);
        box(c, B * tr(x, 1.62f, 1.47f) * sc(0.03f, 0.70f, 0.02f), barCol);
        box(c, B * tr(x, 1.62f, 1.47f) * sc(0.60f, 0.03f, 0.02f), barCol);
        box(c, B * tr(x, 2.12f, 1.44f) * sc(0.84f, 0.07f, 0.14f), trim, MAT_PLASTER);

        for (float sgn : {-1.0f, 1.0f})
            box(c, B * tr(x + sgn * 0.40f, 1.62f, 1.47f) * ry(-sgn * 65.0f) * tr(sgn * 0.15f, 0.0f, 0.0f)
                      * sc(0.30f, 0.80f, 0.04f), shutter, MAT_WOOD);
    }

    // Entrance steps
    box(c, B * tr(0.0f, 0.08f, 1.85f) * sc(1.8f, 0.16f, 0.5f), trim * 0.95f, MAT_PLASTER);
    box(c, B * tr(0.0f, 0.04f, 2.20f) * sc(2.1f, 0.08f, 0.4f), trim * 0.90f, MAT_PLASTER);
}

// Arched wooden footbridge across the river (boats pass underneath)
static float bridgeDeckY(float x)
{
    float u = x / 3.0f;
    return 0.17f + 1.40f * std::max(0.0f, 1.0f - u * u);
}

void drawWoodenBridge(
    GLuint shader,
    const glm::mat4& view,
    const glm::mat4& projection,
    float zPosition)
{
    RenderCtx c{shader, view, projection, 0.0f, false};

    glm::vec3 woodColor(0.38f, 0.21f, 0.10f);
    glm::vec3 darkWood(0.25f, 0.13f, 0.06f);

    // Wooden deck planks following the arch
    const int planks = 15;
    for (int i = 0; i < planks; i++)
    {
        float x = -3.08f + i * 0.44f;
        float y = bridgeDeckY(x);
        float slope = (bridgeDeckY(x + 0.05f) - bridgeDeckY(x - 0.05f)) / 0.10f;
        float ang = glm::degrees(std::atan(slope));

        box(c, tr(x, y, zPosition) * rz(ang) * sc(0.44f, 0.10f, 0.95f),
            (i % 2) ? woodColor : woodColor * 1.12f, MAT_WOOD);
    }

    // Two curved stringer beams under the deck
    for (float z : {-0.34f, 0.34f})
        for (int i = 0; i < planks - 1; i++)
        {
            float x0 = -3.08f + i * 0.44f, x1 = x0 + 0.44f;
            glm::vec3 a(x0, bridgeDeckY(x0) - 0.09f, zPosition + z);
            glm::vec3 b(x1, bridgeDeckY(x1) - 0.09f, zPosition + z);
            glm::vec3 mid = (a + b) * 0.5f;
            float len = glm::length(b - a) + 0.02f;
            float ang = glm::degrees(std::atan2(b.y - a.y, b.x - a.x));
            box(c, tr(mid) * rz(ang) * sc(len, 0.10f, 0.10f), darkWood, MAT_WOOD);
        }

    // Support posts down into the banks
    for (float x : {-2.8f, 2.8f})
        for (float z : {-0.38f, 0.38f})
            box(c, tr(x, 0.30f, zPosition + z) * sc(0.16f, 0.62f, 0.16f), darkWood, MAT_WOOD);

    // Handrails: posts every second plank + sloped rails between them
    for (float z : {-0.43f, 0.43f})
    {
        for (int i = 0; i < planks; i += 2)
        {
            float x = -3.08f + i * 0.44f;
            box(c, tr(x, bridgeDeckY(x) + 0.37f, zPosition + z) * sc(0.09f, 0.72f, 0.09f), darkWood, MAT_WOOD);
        }
        for (int i = 0; i < planks - 1; i++)
        {
            float x0 = -3.08f + i * 0.44f, x1 = x0 + 0.44f;
            glm::vec3 a(x0, bridgeDeckY(x0) + 0.72f, zPosition + z);
            glm::vec3 b(x1, bridgeDeckY(x1) + 0.72f, zPosition + z);
            glm::vec3 mid = (a + b) * 0.5f;
            float len = glm::length(b - a) + 0.02f;
            float ang = glm::degrees(std::atan2(b.y - a.y, b.x - a.x));
            box(c, tr(mid) * rz(ang) * sc(len, 0.08f, 0.08f), woodColor, MAT_WOOD);
        }
    }
}

// ---------------------------------------------------------------- vegetation
// Helper: a cylinder stretched between two points (branches)
static void limb(const RenderCtx& c, glm::vec3 a, glm::vec3 b, float radius, glm::vec3 col, int mat = MAT_WOOD)
{
    glm::vec3 d = b - a;
    float len = glm::length(d);
    if (len < 1e-4f) return;
    d /= len;

    glm::vec3 axis = glm::cross(glm::vec3(0, 1, 0), d);
    float al = glm::length(axis);

    glm::mat4 R(1.0f);
    if (al > 1e-4f)
        R = glm::rotate(glm::mat4(1.0f), std::acos(glm::clamp(d.y, -1.0f, 1.0f)), axis / al);

    cyl(c, tr((a + b) * 0.5f) * R * sc(radius * 2.0f, len, radius * 2.0f), col, mat);
}

// Mango / jackfruit style shade tree: flared roots, spreading limbs and a layered,
// umbrella-like canopy of leaf clumps. `detailed = false` is a cheap version
// for the distant tree line.
void drawShadeTree(const RenderCtx& c, glm::vec3 p, float s, int seed, bool detailed = true)
{
    const glm::vec3 bark(0.33f, 0.20f, 0.10f);
    const glm::vec3 greens[4] = {
        {0.10f, 0.42f, 0.12f}, {0.16f, 0.50f, 0.14f},
        {0.09f, 0.36f, 0.11f}, {0.28f, 0.58f, 0.16f}
    };

    // Flared root base + trunk
    cone(c, tr(p + glm::vec3(0, 0.40f * s, 0)) * sc(1.0f * s, 0.8f * s, 1.0f * s), bark, MAT_WOOD);
    cyl (c, tr(p + glm::vec3(0, 1.15f * s, 0)) * sc(0.34f * s, 1.7f * s, 0.34f * s), bark, MAT_WOOD);

    if (!detailed)
    {
        ball(c, tr(p + glm::vec3(0, 2.9f * s, 0)) * sc(2.8f * s, 2.2f * s, 2.8f * s), greens[seed % 3], MAT_LEAF);
        ball(c, tr(p + glm::vec3(0.8f * s, 2.5f * s, 0.3f * s)) * sc(1.7f * s), greens[(seed + 1) % 3], MAT_LEAF);
        ball(c, tr(p + glm::vec3(-0.8f * s, 2.6f * s, -0.3f * s)) * sc(1.8f * s), greens[(seed + 2) % 3], MAT_LEAF);
        return;
    }

    s *= 0.85f;   // keep the big shade trees in proportion to the houses
    glm::vec3 top = p + glm::vec3(0, 1.95f * s, 0);

    // Three spreading limbs, each carrying a flattened tier of leaves
    for (int k = 0; k < 3; k++)
    {
        float a = seed * 1.7f + k * 2.09f;
        glm::vec3 tip = top + glm::vec3(std::cos(a) * 1.25f * s, 0.9f * s, std::sin(a) * 1.25f * s);
        limb(c, top, tip, 0.11f * s, bark);

        glm::vec3 cc = tip + glm::vec3(0, 0.35f * s, 0);
        ball(c, tr(cc) * sc(2.2f * s, 1.0f * s, 2.2f * s), greens[(k + seed) % 3], MAT_LEAF);

        // Leaf clumps heaped on top of the tier give the bumpy cartoon look
        for (int j = 0; j < 4; j++)
        {
            float b = a + j * 1.57f + rnd(seed + k * 7 + j) * 0.8f;
            float r = (0.55f + 0.35f * rnd(seed + j)) * s;
            ball(c, tr(cc + glm::vec3(std::cos(b) * r, 0.38f * s, std::sin(b) * r))
                      * sc((0.9f + 0.3f * rnd(seed + j + 3)) * s), greens[(k + j + seed) % 4], MAT_LEAF);
        }
    }

    // Crown on top
    ball(c, tr(top + glm::vec3(0, 1.15f * s, 0)) * sc(2.4f * s, 1.5f * s, 2.4f * s), greens[seed % 3], MAT_LEAF);
    for (int j = 0; j < 7; j++)
    {
        float b = j * 0.9f + seed;
        float r = (0.45f + 0.5f * rnd(seed + j * 3)) * s;
        ball(c, tr(top + glm::vec3(std::cos(b) * r, (1.55f + 0.25f * rnd(seed + j)) * s, std::sin(b) * r))
                  * sc((0.9f + 0.35f * rnd(seed + j + 11)) * s), greens[(j + seed) % 4], MAT_LEAF);
    }

    // Blossoms on every other tree
    if (seed % 2 == 0)
        for (int j = 0; j < 7; j++)
        {
            float b = j * 0.9f + seed * 0.3f;
            float r = (0.7f + 0.5f * rnd(seed + j * 5)) * s;
            ball(c, tr(top + glm::vec3(std::cos(b) * r, (1.9f + 0.2f * rnd(seed + j)) * s, std::sin(b) * r))
                      * sc(0.15f * s), {0.95f, 0.55f, 0.68f});
        }
}

// Coconut / betel palm with swaying fronds
void drawPalm(const RenderCtx& c, glm::vec3 p, float s, int seed)
{
    float lean = (rnd(seed) - 0.5f) * 0.9f * s;
    const int segs = 6;
    glm::vec3 top = p;

    for (int i = 0; i < segs; i++)
    {
        float f0 = i / float(segs), f1 = (i + 1) / float(segs);
        glm::vec3 a = p + glm::vec3(lean * f0 * f0, 0.7f * s * i, 0);
        glm::vec3 b = p + glm::vec3(lean * f1 * f1, 0.7f * s * (i + 1), 0);
        glm::vec3 mid = (a + b) * 0.5f;
        float ang = glm::degrees(std::atan2(b.x - a.x, b.y - a.y));
        cyl(c, tr(mid) * rz(-ang) * sc(0.24f * s, 0.80f * s, 0.24f * s),
            (i % 2) ? glm::vec3(0.42f, 0.33f, 0.22f) : glm::vec3(0.36f, 0.27f, 0.17f), MAT_WOOD);
        top = b;
    }

    for (int i = 0; i < 11; i++)
    {
        float a = i * 33.0f + seed * 17.0f;
        float sway = std::sin(c.time * 1.1f + i + seed) * 3.0f;
        glm::mat4 base = tr(top) * ry(a) * rz(-(28.0f + (i % 3) * 8.0f) + sway);
        box(c, base * tr(0.72f * s, 0.0f, 0.0f) * sc(1.45f * s, 0.04f, 0.34f * s), {0.12f, 0.45f, 0.15f}, MAT_LEAF);
        // drooping tip of the frond
        box(c, base * tr(1.45f * s, 0.0f, 0.0f) * rz(-35.0f) * tr(0.28f * s, 0.0f, 0.0f)
                  * sc(0.56f * s, 0.035f, 0.26f * s), {0.10f, 0.40f, 0.13f}, MAT_LEAF);
    }

    for (int i = 0; i < 3; i++)
        ball(c, tr(top + glm::vec3(std::cos(i * 2.1f) * 0.18f * s, -0.15f * s, std::sin(i * 2.1f) * 0.18f * s))
                  * sc(0.26f * s), {0.38f, 0.45f, 0.14f});
}

// Banana clump (common beside village houses)
void drawBanana(const RenderCtx& c, glm::vec3 p, float s, int seed)
{
    for (int k = 0; k < 3; k++)
    {
        glm::vec3 q = p + glm::vec3(std::cos(k * 2.3f + seed) * 0.35f * s, 0, std::sin(k * 2.3f + seed) * 0.35f * s);
        float h = (1.2f + 0.3f * rnd(seed + k)) * s;

        cyl(c, tr(q + glm::vec3(0, h * 0.5f, 0)) * sc(0.20f * s, h, 0.20f * s), {0.45f, 0.62f, 0.25f});

        for (int i = 0; i < 5; i++)
        {
            float a = i * 72.0f + k * 25.0f;
            float sway = std::sin(c.time * 1.4f + i + k) * 3.0f;
            glm::mat4 base = tr(q + glm::vec3(0, h, 0)) * ry(a) * rz(-(48.0f + sway));
            box(c, base * tr(0.75f * s, 0.0f, 0.0f) * sc(1.5f * s, 0.03f, 0.55f * s), {0.25f, 0.58f, 0.15f}, MAT_LEAF);
        }
    }
}

// Bamboo grove
void drawBamboo(const RenderCtx& c, glm::vec3 p, float s, int seed)
{
    for (int i = 0; i < 7; i++)
    {
        float a = i * 0.9f + seed;
        float h = (3.6f + 1.5f * rnd(seed + i)) * s;
        float tiltX = std::cos(a) * 6.0f + std::sin(c.time * 0.9f + i) * 1.2f;
        float tiltZ = std::sin(a) * 6.0f;
        glm::mat4 B = tr(p + glm::vec3(std::cos(a) * 0.25f * s, 0, std::sin(a) * 0.25f * s)) * rz(tiltX) * rx(tiltZ);

        cyl(c, B * tr(0.0f, h * 0.5f, 0.0f) * sc(0.07f * s, h, 0.07f * s), {0.55f, 0.62f, 0.25f});
        cone(c, B * tr(0.0f, h - 0.1f * s, 0.0f) * sc(0.55f * s, 1.2f * s, 0.55f * s), {0.18f, 0.46f, 0.14f}, MAT_LEAF);
        cone(c, B * tr(0.0f, h - 0.9f * s, 0.0f) * sc(0.70f * s, 1.0f * s, 0.70f * s), {0.22f, 0.50f, 0.15f}, MAT_LEAF);
    }
}

void drawHaystack(const RenderCtx& c, glm::vec3 p, float s)
{
    cyl (c, tr(p + glm::vec3(0, 0.7f * s, 0)) * sc(1.1f * s, 1.4f * s, 1.1f * s), {0.80f, 0.65f, 0.25f}, MAT_FABRIC);
    cone(c, tr(p + glm::vec3(0, 1.8f * s, 0)) * sc(1.2f * s, 0.9f * s, 1.2f * s), {0.78f, 0.62f, 0.22f}, MAT_FABRIC);
}

void drawScarecrow(const RenderCtx& c, glm::vec3 p)
{
    float sway = std::sin(c.time * 1.3f) * 3.0f;
    glm::mat4 B = tr(p) * rz(sway);

    box (c, B * tr(0, 0.7f, 0) * sc(0.07f, 1.4f, 0.07f), {0.40f, 0.28f, 0.15f}, MAT_WOOD);
    box (c, B * tr(0, 1.15f, 0) * sc(1.1f, 0.06f, 0.06f), {0.40f, 0.28f, 0.15f}, MAT_WOOD);
    box (c, B * tr(0, 1.0f, 0) * sc(0.38f, 0.45f, 0.2f), {0.75f, 0.25f, 0.20f}, MAT_FABRIC);
    ball(c, B * tr(0, 1.5f, 0) * sc(0.28f), {0.58f, 0.34f, 0.20f});
    cone(c, B * tr(0, 1.72f, 0) * sc(0.55f, 0.22f, 0.55f), {0.78f, 0.65f, 0.28f}, MAT_FABRIC);
}

// ---------------------------------------------------------------- people
enum Pose { POSE_IDLE, POSE_WALK, POSE_CARRY, POSE_FARM, POSE_NET, POSE_ROW, POSE_WASH,
            POSE_RING, POSE_PLAY, POSE_JUMP, POSE_SIT, POSE_SITROW };

void drawPerson(const RenderCtx& c,
                const glm::mat4& base,
                float phase,
                glm::vec3 shirt,
                glm::vec3 lower,
                Pose pose,
                float scale = 1.0f,
                bool female = false,
                bool hat = false)
{
    const float t = c.time;
    glm::mat4 B = base * sc(scale * 1.2f);

    glm::vec3 skin = (rnd(int(phase * 10.0f)) > 0.5f) ? glm::vec3(0.62f, 0.42f, 0.28f)
                                                      : glm::vec3(0.52f, 0.34f, 0.22f);

    float swing = 0, bend = 0, armL = 0, armR = 0, bob = 0, spread = 0;
    bool sit = false;

    switch (pose)
    {
    case POSE_WALK:
        swing = std::sin(t * 6.5f + phase) * 30.0f;
        armL = -swing * 0.8f; armR = swing * 0.8f;
        bob = std::fabs(std::cos(t * 6.5f + phase)) * 0.025f;
        break;
    case POSE_CARRY:
        swing = std::sin(t * 5.5f + phase) * 20.0f;
        armL = -swing * 0.6f; armR = 172.0f;
        bob = std::fabs(std::cos(t * 5.5f + phase)) * 0.02f;
        break;
    case POSE_FARM:
        bend = 52.0f + 12.0f * std::sin(t * 1.4f + phase);
        armL = armR = -bend + 30.0f * std::sin(t * 1.4f + phase);
        break;
    case POSE_NET:
        armL = -95.0f + 45.0f * std::sin(t * 1.2f + phase);
        armR = -95.0f + 45.0f * std::sin(t * 1.2f + phase + 0.4f);
        bend = 8.0f;
        break;
    case POSE_ROW:
        armL = -55.0f + 28.0f * std::sin(t * 1.6f + phase);
        armR = -55.0f + 28.0f * std::sin(t * 1.6f + phase + 0.5f);
        bend = 6.0f * std::sin(t * 1.6f + phase);
        break;
    case POSE_WASH:
        bend = 55.0f;
        armL = armR = -bend + 25.0f * std::sin(t * 2.2f + phase);
        break;
    case POSE_RING:   // children holding hands in a circle
        spread = 80.0f;
        swing = std::sin(t * 4.0f + phase) * 18.0f;
        bob = std::fabs(std::sin(t * 3.0f + phase)) * 0.025f;
        break;
    case POSE_PLAY:   // catching and throwing a ball
        bob = std::fabs(std::sin(t * 3.2f + phase)) * 0.06f;
        armL = -85.0f + 25.0f * std::sin(t * 3.2f + phase);
        armR = -85.0f + 25.0f * std::sin(t * 3.2f + phase + 1.0f);
        bend = 6.0f;
        break;
    case POSE_JUMP:   // jumping with arms up
        bob = std::fabs(std::sin(t * 3.6f + phase)) * 0.20f;
        armL = armR = 165.0f + 15.0f * std::sin(t * 7.0f + phase);
        swing = std::sin(t * 3.6f + phase) * 10.0f;
        break;
    case POSE_SIT:    // sitting on a swing / boat seat
        sit = true;
        armL = armR = -30.0f;
        break;
    case POSE_SITROW: // sitting and rowing
        sit = true;
        armL = -50.0f + 28.0f * std::sin(t * 1.6f + phase);
        armR = -50.0f + 28.0f * std::sin(t * 1.6f + phase + 0.5f);
        bend = 6.0f * std::sin(t * 1.6f + phase);
        break;
    default:   // idle with a friendly wave
        armR = 150.0f + 22.0f * std::sin(t * 5.0f + phase);
        bob = std::sin(t * 1.5f + phase) * 0.006f;
        break;
    }

    float legR = sit ? -80.0f : swing;
    float legL = sit ? -80.0f : -swing;

    glm::mat4 hips = B * tr(0.0f, 0.40f + bob, 0.0f);

    // Legs (lungi / trousers)
    for (float s : {-1.0f, 1.0f})
    {
        float a = (s > 0 ? legR : legL);
        box(c, hips * tr(0.065f * s, 0, 0) * rx(a) * tr(0, -0.2f, 0) * sc(0.115f, 0.40f, 0.115f),
            female ? skin : lower, female ? MAT_FLAT : MAT_FABRIC);
    }

    // Sari skirt for women
    if (female)
        cyl(c, hips * tr(0.0f, -0.10f, 0.0f) * sc(0.34f, 0.46f, 0.26f), lower, MAT_FABRIC);

    // Upper body (bends forward from the hips)
    glm::mat4 tm = hips * rx(bend);

    box (c, tm * tr(0.0f, 0.21f, 0.0f) * sc(0.26f, 0.42f, 0.16f), shirt, MAT_FABRIC);
    ball(c, tm * tr(0.0f, 0.51f, 0.0f) * sc(0.19f, 0.21f, 0.19f), skin);
    ball(c, tm * tr(0.0f, 0.57f, -0.015f) * sc(0.20f, 0.12f, 0.20f), {0.06f, 0.04f, 0.03f});

    if (female)
        box(c, tm * tr(0.0f, 0.45f, -0.10f) * sc(0.16f, 0.30f, 0.05f), {0.06f, 0.04f, 0.03f});

    if (hat)
        cone(c, tm * tr(0.0f, 0.65f, 0.0f) * sc(0.40f, 0.16f, 0.40f), {0.80f, 0.68f, 0.30f}, MAT_FABRIC);

    if (pose == POSE_CARRY)
    {
        ball(c, tm * tr(0.0f, 0.73f, 0.0f) * sc(0.22f, 0.20f, 0.22f), {0.65f, 0.30f, 0.17f});
        cyl (c, tm * tr(0.0f, 0.66f, 0.0f) * sc(0.10f, 0.07f, 0.10f), {0.60f, 0.28f, 0.16f});
    }

    // Arms
    for (float s : {-1.0f, 1.0f})
    {
        float a = (s > 0) ? armR : armL;
        glm::mat4 shoulder = tm * tr(0.165f * s, 0.38f, 0.0f) * rz(s * spread) * rx(a);
        box (c, shoulder * tr(0.0f, -0.17f, 0.0f) * sc(0.075f, 0.34f, 0.075f), shirt, MAT_FABRIC);
        ball(c, shoulder * tr(0.0f, -0.35f, 0.0f) * sc(0.08f), skin);
    }

    // Pole for the boatman
    if (pose == POSE_ROW)
        cyl(c, hips * tr(0.2f, 0.1f, 0.45f) * rx(-25.0f) * sc(0.04f, 2.2f, 0.04f), {0.55f, 0.45f, 0.22f});
}

// ---------------------------------------------------------------- boats
enum BoatType { BOAT_FISHING, BOAT_PASSENGER, BOAT_MOORED };

// Simple wooden nouka (no sail, no canopy). The boat faces +z.
void drawBoat(const RenderCtx& c, glm::vec3 pos, float yaw, float phase, BoatType type)
{
    const float t = c.time;
    const float calm = (type == BOAT_MOORED) ? 0.5f : 1.0f;

    float bob   = 0.025f * calm * std::sin(t * 1.7f + phase);
    float roll  = 2.5f * calm * std::sin(t * 1.3f + phase);
    float pitch = 1.5f * calm * std::sin(t * 1.1f + phase * 0.7f);

    glm::mat4 B = tr(pos + glm::vec3(0, bob, 0)) * ry(yaw) * rz(roll) * rx(pitch) * sc(1.15f);

    glm::vec3 plank = glm::vec3(0.42f, 0.26f, 0.12f);
    glm::vec3 trim  = (type == BOAT_FISHING)   ? glm::vec3(0.15f, 0.40f, 0.55f)
                    : (type == BOAT_PASSENGER) ? glm::vec3(0.70f, 0.22f, 0.15f)
                                               : glm::vec3(0.85f, 0.70f, 0.20f);

    float len = (type == BOAT_PASSENGER) ? 3.2f : 2.7f;

    // Keel / floor
    box(c, B * tr(0.0f, 0.06f, 0.0f) * sc(0.62f, 0.08f, len), {0.18f, 0.10f, 0.06f}, MAT_WOOD);
    box(c, B * tr(0.0f, 0.11f, 0.0f) * sc(0.55f, 0.03f, len - 0.2f), {0.60f, 0.45f, 0.25f}, MAT_WOOD);

    // Flared sides with a painted gunwale
    for (float s : {-1.0f, 1.0f})
    {
        box(c, B * tr(0.33f * s, 0.23f, 0.0f) * rz(-s * 12.0f) * sc(0.07f, 0.34f, len), plank, MAT_WOOD);
        box(c, B * tr(0.37f * s, 0.41f, 0.0f) * sc(0.10f, 0.05f, len), trim, MAT_WOOD);
    }

    // Upswept bow and stern
    for (float e : {-1.0f, 1.0f})
    {
        float up = (e > 0) ? 1.0f : 0.7f;
        box(c, B * tr(0.0f, 0.22f, e * (len * 0.5f + 0.05f)) * sc(0.55f, 0.34f, 0.07f), plank, MAT_WOOD);
        box(c, B * tr(0.0f, 0.30f + 0.12f * up, e * (len * 0.5f + 0.22f)) * rx(-e * 38.0f) * sc(0.40f, 0.05f, 0.55f), plank, MAT_WOOD);
        box(c, B * tr(0.0f, 0.46f + 0.24f * up, e * (len * 0.5f + 0.42f)) * sc(0.10f, 0.10f, 0.14f), trim, MAT_WOOD);
    }

    // Seats
    for (float z : {-0.55f, 0.45f})
        box(c, B * tr(0.0f, 0.30f, z) * sc(0.70f, 0.04f, 0.18f), plank * 1.2f, MAT_WOOD);

    if (type == BOAT_MOORED) return;

    // Oars sweep back and forth while rowing
    float sweep = 18.0f * std::sin(t * 1.6f + phase);
    for (float s : {-1.0f, 1.0f})
    {
        glm::mat4 O = B * tr(s * 0.40f, 0.45f, -0.55f) * ry(s * sweep) * rz(-s * 115.0f);
        cyl(c, O * tr(0.0f, 0.45f, 0.0f) * sc(0.05f, 1.9f, 0.05f), {0.55f, 0.42f, 0.22f}, MAT_WOOD);
        box(c, O * tr(0.0f, 1.32f, 0.0f) * sc(0.20f, 0.50f, 0.03f), {0.50f, 0.36f, 0.18f}, MAT_WOOD);
    }

    // Seated crew (low enough to pass under the bridge)
    drawPerson(c, B * tr(0.0f, -0.11f, -0.55f), phase + 1.0f,
               (type == BOAT_FISHING) ? glm::vec3(0.55f, 0.35f, 0.20f) : glm::vec3(0.25f, 0.45f, 0.65f),
               {0.80f, 0.80f, 0.80f}, POSE_SITROW, 0.9f);

    if (type == BOAT_PASSENGER)
        drawPerson(c, B * tr(0.0f, -0.11f, 0.45f), phase + 2.0f,
                   {0.85f, 0.30f, 0.45f}, {0.85f, 0.30f, 0.45f}, POSE_SIT, 0.9f, true);
}

// ---------------------------------------------------------------- birds & ducks
void drawBird(const RenderCtx& c, glm::vec3 pos, float yaw, float phase, float s)
{
    float flap = std::sin(c.time * 8.0f + phase) * 38.0f;
    glm::mat4 B = tr(pos) * ry(yaw) * sc(s);

    glm::vec3 white(0.95f, 0.95f, 0.93f);

    box (c, B * sc(0.14f, 0.14f, 0.55f), white);
    ball(c, B * tr(0.0f, 0.06f, 0.33f) * sc(0.10f), white);
    cone(c, B * tr(0.0f, 0.06f, 0.44f) * rx(90.0f) * sc(0.035f, 0.18f, 0.035f), {0.95f, 0.75f, 0.15f});
    box (c, B * tr(0.0f, -0.02f, -0.38f) * sc(0.04f, 0.03f, 0.35f), {0.30f, 0.28f, 0.22f});

    for (float w : {-1.0f, 1.0f})
    {
        glm::mat4 W = B * tr(0.05f * w, 0.03f, 0.05f) * rz(w * flap);
        box(c, W * tr(0.45f * w, 0.0f, 0.0f) * sc(0.9f, 0.02f, 0.34f), white);
        box(c, W * tr(0.95f * w, 0.0f, 0.0f) * sc(0.25f, 0.02f, 0.26f), {0.25f, 0.25f, 0.28f});
    }
}

void drawDuck(const RenderCtx& c, glm::vec3 pos, float yaw, float phase)
{
    float b = 0.01f * std::sin(c.time * 2.0f + phase);
    glm::mat4 B = tr(pos + glm::vec3(0, b, 0)) * ry(yaw);

    ball(c, B * tr(0.0f, 0.05f, 0.0f) * sc(0.24f, 0.18f, 0.38f), {0.94f, 0.92f, 0.85f});
    ball(c, B * tr(0.0f, 0.18f, 0.16f) * sc(0.13f), {0.12f, 0.30f, 0.15f});
    box (c, B * tr(0.0f, 0.17f, 0.25f) * sc(0.06f, 0.025f, 0.09f), {0.95f, 0.60f, 0.10f});
}

// Wooden swing with a child on it
void drawSwing(const RenderCtx& c, float px, float pz)
{
    const glm::vec3 wood(0.42f, 0.27f, 0.14f);

    for (float z : {-0.8f, 0.8f})
        for (float s : {-1.0f, 1.0f})
            box(c, tr(px + s * 0.28f, 0.85f, pz + z) * rz(-s * 17.0f) * sc(0.07f, 1.80f, 0.07f), wood, MAT_WOOD);

    box(c, tr(px, 1.70f, pz) * sc(0.09f, 0.09f, 1.75f), wood, MAT_WOOD);

    float angle = 28.0f * std::sin(c.time * 1.7f);
    glm::mat4 M = tr(px, 1.66f, pz) * rz(angle);

    for (float z : {-0.28f, 0.28f})
        box(c, M * tr(0.0f, -0.5f, z) * sc(0.02f, 1.0f, 0.02f), {0.75f, 0.65f, 0.40f});

    box(c, M * tr(0.0f, -1.0f, 0.0f) * sc(0.30f, 0.05f, 0.75f), wood * 1.2f, MAT_WOOD);

    drawPerson(c, M * tr(0.0f, -1.0f - 0.29f + 0.02f, 0.0f) * ry(90.0f), 7.0f,
               {0.90f, 0.30f, 0.45f}, {0.25f, 0.30f, 0.60f}, POSE_SIT, 0.6f, true);
}

// ---------------------------------------------------------------- scene
const glm::vec3 SUN_DIR = glm::normalize(glm::vec3(-0.5f, 1.0f, 0.6f));

// Local pond layout
struct Pond { float x, z, r; };
const Pond PONDS[2] = { {10.5f, 4.25f, 1.0f}, {-10.4f, -9.2f, 1.0f} };

// Houses sit on both sides of the river, facing the lanes, with space between them
struct HouseSpot
{
    float x, z, yaw;
    bool dalan;
    glm::vec3 wall, trim;
    bool annex, upper;
};

const glm::vec3 NO_COL(0.0f);
const glm::vec3 MINT(0.62f, 0.78f, 0.66f),  MINT_T(0.74f, 0.45f, 0.40f);
const glm::vec3 SAND(0.86f, 0.74f, 0.52f),  SAND_T(0.70f, 0.38f, 0.30f);
const glm::vec3 PINK(0.92f, 0.62f, 0.58f),  PINK_T(0.52f, 0.30f, 0.30f);
const glm::vec3 SKY (0.60f, 0.74f, 0.88f),  SKY_T (0.80f, 0.78f, 0.70f);
const glm::vec3 YEL (0.93f, 0.82f, 0.45f),  YEL_T (0.62f, 0.34f, 0.25f);

const HouseSpot HOUSES[] = {
    // west bank (yaw +90: veranda faces the lane)
    {-7.0f, -19.0f,  90.0f, false, NO_COL, NO_COL, false, false},
    {-7.0f, -12.5f,  90.0f, true,  MINT,   MINT_T, false, false},
    {-7.0f,  -6.0f,  90.0f, false, NO_COL, NO_COL, false, false},
    {-7.0f,   0.5f,  90.0f, true,  SKY,    SKY_T,  false, true },
    {-7.0f,  13.0f,  90.0f, false, NO_COL, NO_COL, false, false},
    {-7.0f,  19.5f,  90.0f, true,  YEL,    YEL_T,  false, false},
    // east bank (yaw -90)
    { 7.0f, -19.0f, -90.0f, true,  PINK,   PINK_T, true,  false},
    { 7.0f, -12.0f, -90.0f, false, NO_COL, NO_COL, false, false},
    { 7.0f,  -5.5f, -90.0f, true,  SAND,   SAND_T, false, true },
    { 7.0f,   1.0f, -90.0f, false, NO_COL, NO_COL, false, false},
    { 7.0f,   7.5f, -90.0f, true,  MINT,   MINT_T, true,  false},
    { 7.0f,  15.0f, -90.0f, false, NO_COL, NO_COL, false, false},
    { 7.0f,  21.0f, -90.0f, true,  SAND,   SAND_T, false, false}
};
const int NUM_HOUSES = sizeof(HOUSES) / sizeof(HOUSES[0]);

// Paddy fields lie behind the houses
struct FieldSpot { float x, z, w, d; glm::vec3 col; };

const glm::vec3 PADDY_A(0.35f, 0.68f, 0.22f), PADDY_B(0.45f, 0.70f, 0.25f), RIPE(0.78f, 0.64f, 0.20f);

const FieldSpot FIELDS[] = {
    {-16.0f, -20.0f, 8.0f, 6.4f, PADDY_A}, {-16.0f, -12.5f, 8.0f, 6.4f, RIPE},
    {-16.0f,  -5.0f, 8.0f, 6.4f, PADDY_B}, {-16.0f,   2.5f, 8.0f, 6.4f, PADDY_A},
    {-16.0f,  10.0f, 8.0f, 6.4f, PADDY_B}, {-16.0f,  17.5f, 8.0f, 6.4f, RIPE},
    { 16.0f, -18.5f, 8.0f, 6.4f, PADDY_B}, { 16.0f, -11.0f, 8.0f, 6.4f, PADDY_A},
    { 16.0f,  -3.5f, 8.0f, 6.4f, RIPE},    { 16.0f,   4.0f, 8.0f, 6.4f, PADDY_B},
    { 16.0f,  11.5f, 8.0f, 6.4f, PADDY_A}, { 16.0f,  19.0f, 8.0f, 6.4f, PADDY_B}
};
const int NUM_FIELDS = sizeof(FIELDS) / sizeof(FIELDS[0]);

// True where a tree must not be planted (river, lanes, houses, ponds, fields, play yard)
static bool blockedSpot(float x, float z)
{
    if (std::fabs(x) < 3.9f) return true;

    for (const HouseSpot& h : HOUSES)
    {
        float front = 3.9f, back = 2.9f;
        float x0 = (h.x < 0) ? h.x - back  : h.x - front;
        float x1 = (h.x < 0) ? h.x + front : h.x + back;
        float z1 = h.z + (h.annex ? 4.2f : 2.4f);
        if (x > x0 && x < x1 && z > h.z - 2.4f && z < z1) return true;
    }

    for (const Pond& p : PONDS)
        if (std::hypot(x - p.x, z - p.z) < p.r + 1.5f) return true;

    for (const FieldSpot& f : FIELDS)
        if (std::fabs(x - f.x) < f.w * 0.5f + 0.8f && std::fabs(z - f.z) < f.d * 0.5f + 0.8f) return true;

    if (x > -10.2f && x < -3.6f && z > 4.0f && z < 10.0f) return true;   // play yard

    return false;
}

struct TreeSpot { float x, z; int type; float s; };

static std::vector<TreeSpot> buildScatter()
{
    std::vector<TreeSpot> out;
    for (int i = 0; i < 900 && out.size() < 80; i++)
    {
        float x = -11.3f + 22.6f * rnd(i * 4 + 1);
        float z = -27.0f + 54.0f * rnd(i * 4 + 2);
        if (blockedSpot(x, z)) continue;

        bool crowded = false;
        for (const TreeSpot& o : out)
            if (std::hypot(o.x - x, o.z - z) < 2.6f) { crowded = true; break; }
        if (crowded) continue;

        float r = rnd(i * 4 + 3);
        int type = (r < 0.35f) ? 0 : (r < 0.60f) ? 1 : (r < 0.85f) ? 2 : 3;
        out.push_back({x, z, type, 0.85f + 0.3f * rnd(i * 4 + 4)});
    }
    return out;
}

void drawScene(GLuint shader,
               const glm::mat4& view,
               const glm::mat4& projection,
               float t,
               bool shadowPass)
{
    RenderCtx c{shader, view, projection, t, shadowPass};

    const glm::vec3 grass(0.27f, 0.50f, 0.17f);
    const glm::vec3 mudBund(0.45f, 0.33f, 0.18f);
    const glm::vec3 dirt(0.58f, 0.45f, 0.30f);

    // ---------------------------------------------------- terrain
    if (!shadowPass)
    {
        // Endless delta plain around the village
        drawCube(shader, view, projection,
            {0.0f, -0.31f, 0.0f}, {600.0f, 0.5f, 600.0f},
            {0.24f, 0.44f, 0.16f}, glm::vec3(0.0f), false, t, MAT_GROUND);
    }

    // Village terrain
    drawCube(shader, view, projection,
        {0.0f, -0.3f, 0.0f},
        {70.0f, 0.5f, 70.0f},
        grass, glm::vec3(0.0f), false, t, MAT_GROUND);

    // River bed and banks (continue far past the village)
    const float riverLen = 600.0f;

    if (!shadowPass)
    {
        drawCube(shader, view, projection,
            {0.0f, -0.03f, 0.0f}, {3.0f, 0.06f, riverLen},
            {0.30f, 0.24f, 0.14f}, glm::vec3(0.0f), false, t, MAT_DIRT);
    }

    // Left / right riverbank
    for (float s : {-1.0f, 1.0f})
        drawCube(shader, view, projection,
            {1.68f * s, 0.02f, 0.0f},
            {0.45f, 0.18f, riverLen},
            {0.47f, 0.35f, 0.19f}, glm::vec3(0.0f), false, t, MAT_DIRT);

    // ---------------------------------------------------- roads
    // Two dirt lanes along the river + the road landing at the bridge
    for (float x : {-2.9f, 2.9f})
        drawCube(shader, view, projection,
            {x, -0.03f, 0.0f}, {0.9f, 0.04f, 160.0f}, dirt,
            glm::vec3(0.0f), false, t, MAT_DIRT);

    for (float s : {-1.0f, 1.0f})
        drawCube(shader, view, projection,
            {2.4f * s, -0.03f, -3.0f}, {1.1f, 0.04f, 0.9f}, dirt,
            glm::vec3(0.0f), false, t, MAT_DIRT);

    // Children's play yard between two houses on the west bank
    drawCube(shader, view, projection,
        {-6.4f, -0.03f, 7.0f}, {6.2f, 0.05f, 2.8f}, {0.66f, 0.54f, 0.38f},
        glm::vec3(0.0f), false, t, MAT_DIRT);

    // ---------------------------------------------------- agricultural fields (behind the houses)
    for (int i = 0; i < NUM_FIELDS; i++)
    {
        const FieldSpot& f = FIELDS[i];

        drawCube(shader, view, projection,
            {f.x, 0.0f, f.z}, {f.w, 0.08f, f.d}, f.col,
            glm::vec3(0.0f), false, t, MAT_CROP);

        // Low mud bunds (aal) around each paddy
        for (float sgn : {-1.0f, 1.0f})
        {
            drawCube(shader, view, projection,
                {f.x + (f.w * 0.5f + 0.05f) * sgn, 0.05f, f.z}, {0.18f, 0.14f, f.d + 0.3f}, mudBund,
                glm::vec3(0.0f), false, t, MAT_DIRT);
            drawCube(shader, view, projection,
                {f.x, 0.05f, f.z + (f.d * 0.5f + 0.05f) * sgn}, {f.w + 0.3f, 0.14f, 0.18f}, mudBund,
                glm::vec3(0.0f), false, t, MAT_DIRT);
        }

        if (i % 4 == 1)
            drawScarecrow(c, {f.x + 1.8f, 0.04f, f.z + 0.8f});
    }

    // ---------------------------------------------------- ponds
    for (int i = 0; i < 2; i++)
    {
        const Pond& p = PONDS[i];

        // Raised muddy rim
        cyl(c, tr(p.x, -0.01f, p.z) * sc(p.r * 2.0f + 0.7f, 0.10f, p.r * 2.0f + 0.7f),
            {0.40f, 0.30f, 0.17f}, MAT_DIRT);
    }

    // ---------------------------------------------------- houses
    for (int i = 0; i < NUM_HOUSES; i++)
    {
        const HouseSpot& h = HOUSES[i];

        if (h.dalan)
            drawDalan(shader, view, projection, {h.x, 0.0f, h.z}, t, h.yaw, h.wall, h.trim, h.annex, h.upper);
        else
            drawHouse(shader, view, projection, {h.x, 0.0f, h.z}, t, h.yaw);
    }

    // ---------------------------------------------------- bridge
    drawWoodenBridge(shader, view, projection, -3.0f);

    // ---------------------------------------------------- vegetation
    // Shade trees right beside the bridge
    drawShadeTree(c, {-5.4f, -0.04f, -2.75f}, 1.0f, 3);
    drawShadeTree(c, { 5.4f, -0.04f, -2.2f},  0.95f, 8);

    // Scattered village trees: placed once, away from houses, fields, ponds and lanes
    static const std::vector<TreeSpot> scatter = buildScatter();

    int seed = 1;
    for (const TreeSpot& ts : scatter)
    {
        glm::vec3 p(ts.x, -0.04f, ts.z);
        bool near = glm::length(glm::vec2(p.x - g_camPos.x, p.z - g_camPos.z)) < 34.0f;

        switch (ts.type)
        {
        case 0: drawShadeTree(c, p, ts.s, seed, near); break;
        case 1: drawPalm(c, p, ts.s, seed);            break;
        case 2: drawBanana(c, p, ts.s, seed);          break;
        default: drawBamboo(c, p, ts.s, seed);         break;
        }
        seed += 7;
    }

    drawHaystack(c, { 10.2f, -0.04f, -8.6f}, 1.0f);
    drawHaystack(c, {-10.3f, -0.04f, -2.6f}, 1.0f);
    drawHaystack(c, { 10.4f, -0.04f, 17.8f}, 1.1f);

    // Distant tree line that gives the plain depth
    if (!shadowPass)
    {
        for (int i = 0; i < 120; i++)
        {
            float a = rnd(i * 3 + 1) * 2.0f * PI;
            float r = 33.0f + 75.0f * rnd(i * 3 + 2);
            float x = std::cos(a) * r, z = std::sin(a) * r;

            if (std::fabs(x) < 3.5f) continue;   // keep the river clear

            glm::vec3 p(x, -0.04f, z);
            if (glm::length(glm::vec2(x - g_camPos.x, z - g_camPos.z)) < 12.0f) continue;
            if (rnd(i * 3 + 3) > 0.45f) drawShadeTree(c, p, 1.1f + rnd(i), i * 5, false);
            else                         drawPalm(c, p, 1.1f + rnd(i) * 0.4f, i * 5);
        }
    }

    // Reeds along both banks
    if (!shadowPass)
    {
        for (int i = 0; i < 90; i++)
        {
            float z = -26.0f + 52.0f * rnd(i * 2 + 40);
            for (float s : {-1.0f, 1.0f})
            {
                if (rnd(i * 5 + (s > 0 ? 1 : 2)) < 0.4f) continue;
                float x = s * (1.95f + 0.35f * rnd(i * 3 + 7));
                for (int k = 0; k < 4; k++)
                {
                    float h = 0.7f + 0.6f * rnd(i * 11 + k);
                    float sway = std::sin(t * 1.5f + i + k) * 4.0f + (k - 1.5f) * 6.0f;
                    box(c, tr(x + k * 0.05f, 0.1f + h * 0.5f, z + k * 0.04f) * rz(sway) * sc(0.035f, h, 0.035f),
                        {0.35f, 0.50f, 0.20f}, MAT_LEAF);
                }
            }
        }
    }

    // ---------------------------------------------------- everyday life
    // Villagers walking along both lanes
    drawPerson(c, tr(3.15f, -0.02f, -30.0f + std::fmod(t * 0.75f + 24.0f, 60.0f)), 0.0f,
               {0.88f, 0.88f, 0.82f}, {0.20f, 0.30f, 0.62f}, POSE_WALK, 0.95f);
    drawPerson(c, tr(3.0f, -0.02f, 30.0f - std::fmod(t * 0.55f + 7.0f, 60.0f)) * ry(180.0f), 0.9f,
               {0.35f, 0.55f, 0.35f}, {0.40f, 0.30f, 0.20f}, POSE_WALK, 0.95f, false, true);
    drawPerson(c, tr(-3.15f, -0.02f, 30.0f - std::fmod(t * 0.65f + 12.0f, 60.0f)) * ry(180.0f), 1.7f,
               {0.85f, 0.25f, 0.20f}, {0.85f, 0.25f, 0.20f}, POSE_CARRY, 0.9f, true);
    drawPerson(c, tr(-2.95f, -0.02f, -30.0f + std::fmod(t * 0.6f + 40.0f, 60.0f)), 2.9f,
               {0.75f, 0.55f, 0.25f}, {0.25f, 0.25f, 0.30f}, POSE_WALK, 0.95f);

    // Man crossing the arched bridge back and forth
    {
        float u = std::fmod(t * 0.095f, 2.0f);
        float f = (u < 1.0f) ? u : 2.0f - u;
        float x = -3.7f + 7.4f * f;
        float y = (std::fabs(x) < 3.1f) ? bridgeDeckY(x) + 0.05f : -0.02f;
        drawPerson(c, tr(x, y, -3.0f) * ry((u < 1.0f) ? 90.0f : -90.0f), 3.1f,
                   {0.95f, 0.95f, 0.95f}, {0.25f, 0.25f, 0.28f}, POSE_WALK, 0.95f, false, true);
    }

    // Farmers working in every other paddy
    {
        const glm::vec3 shirtsF[4] = {
            {0.80f, 0.70f, 0.40f}, {0.35f, 0.55f, 0.60f}, {0.75f, 0.35f, 0.30f}, {0.55f, 0.65f, 0.35f}
        };
        for (int i = 0; i < NUM_FIELDS; i += 2)
        {
            const FieldSpot& f = FIELDS[i];
            float dir = (i % 4 == 0) ? 1.0f : -1.0f;
            drawPerson(c, tr(f.x + 1.8f * std::sin(t * 0.13f + i), 0.06f, f.z - 0.6f + (i % 3) * 0.5f) * ry(dir * 90.0f),
                       i * 0.7f, shirtsF[(i / 2) % 4], {0.40f, 0.30f, 0.30f}, POSE_FARM, 0.95f, false, true);
        }
    }

    // Woman washing at the lily pond
    drawPerson(c, tr(-8.8f, 0.02f, -9.2f) * ry(-90.0f), 4.0f,
               {0.25f, 0.55f, 0.35f}, {0.25f, 0.55f, 0.35f}, POSE_WASH, 0.9f, true);

    // Neighbours waving from the verandas of the mud houses
    for (int i = 0; i < NUM_HOUSES; i++)
    {
        const HouseSpot& h = HOUSES[i];
        if (h.dalan || (i % 2) != 0) continue;
        drawPerson(c, tr(h.x, 0.0f, h.z) * ry(h.yaw) * tr(0.0f, 0.31f, 2.05f), 6.0f + i,
                   {0.35f + 0.1f * (i % 3), 0.55f, 0.75f - 0.1f * (i % 3)}, {0.35f, 0.18f, 0.14f}, POSE_IDLE, 0.9f);
    }

    // ---------------------------------------------------- children's play yard
    {
        const glm::vec3 shirts[8] = {
            {0.90f, 0.75f, 0.20f}, {0.85f, 0.25f, 0.25f}, {0.25f, 0.60f, 0.35f}, {0.30f, 0.45f, 0.85f},
            {0.95f, 0.50f, 0.15f}, {0.65f, 0.30f, 0.70f}, {0.20f, 0.65f, 0.70f}, {0.90f, 0.35f, 0.55f}
        };
        const float PZ = 7.0f;

        // Four children dancing in a ring, one jumping in the middle
        const glm::vec2 C1(-7.3f, PZ);
        for (int k = 0; k < 4; k++)
        {
            float th = t * 0.7f + k * PI * 0.5f;
            glm::vec3 p(C1.x + 0.7f * std::cos(th), -0.02f, C1.y + 0.7f * std::sin(th));
            float yaw = glm::degrees(std::atan2(-std::cos(th), -std::sin(th)));
            drawPerson(c, tr(p) * ry(yaw), k * 1.3f, shirts[k], {0.25f + 0.1f * k, 0.30f, 0.55f}, POSE_RING, 0.6f, k % 2 == 1);
        }
        drawPerson(c, tr(C1.x, -0.02f, C1.y) * ry(t * 40.0f), 2.2f, shirts[4], {0.20f, 0.35f, 0.60f}, POSE_JUMP, 0.5f);

        // Two children tossing a ball
        drawPerson(c, tr(-5.75f, -0.02f, PZ) * ry(90.0f),  0.4f, shirts[5], {0.30f, 0.30f, 0.30f}, POSE_PLAY, 0.6f);
        drawPerson(c, tr(-4.35f, -0.02f, PZ) * ry(-90.0f), 1.6f, shirts[6], {0.50f, 0.20f, 0.15f}, POSE_PLAY, 0.6f, true);

        float u = std::fmod(t * 0.45f, 2.0f);
        float f = (u < 1.0f) ? u : 2.0f - u;
        ball(c, tr(glm::mix(-5.55f, -4.55f, f), 0.50f + 0.80f * 4.0f * f * (1.0f - f), PZ) * sc(0.17f),
             {0.88f, 0.22f, 0.15f});

        // Swing with a little girl on it
        drawSwing(c, -8.9f, PZ);
    }

    // ---------------------------------------------------- boats (simple rowing boats)
    {
        float z = -45.0f + std::fmod(t * 0.9f + 30.0f, 90.0f);
        drawBoat(c, {-0.55f, 0.0f, z}, 0.0f, 0.0f, BOAT_FISHING);
    }
    {
        float z = 45.0f - std::fmod(t * 1.0f + 10.0f, 90.0f);
        drawBoat(c, {0.55f, 0.0f, z}, 180.0f, 1.9f, BOAT_PASSENGER);
    }
    // One boat tied up at the bank
    drawBoat(c, {0.95f, 0.0f, 11.0f}, 10.0f, 3.3f, BOAT_MOORED);

    // ---------------------------------------------------- birds
    for (int i = 0; i < 12; i++)
    {
        float a = t * 0.12f + i * 0.5f;
        float r = 18.0f + (i % 3) * 4.0f;
        glm::vec3 p(std::cos(a) * r, 7.0f + 1.0f * std::sin(t * 0.6f + i) + (i % 3) * 0.7f, std::sin(a) * r);
        float yaw = glm::degrees(-a);   // face the direction of travel
        drawBird(c, p, yaw, i * 0.8f, 0.4f);
    }

    // ---------------------------------------------------- ducks
    for (int i = 0; i < 4; i++)
    {
        float a = t * (0.25f + 0.04f * i) + i * 1.6f;
        float r = 0.45f + 0.1f * (i % 2);
        glm::vec3 p(PONDS[0].x + r * std::cos(a), 0.06f, PONDS[0].z + r * std::sin(a));
        drawDuck(c, p, glm::degrees(-a), i);
    }

    if (shadowPass) return;

    // ---------------------------------------------------- water (blended, drawn last)
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    // Animated river
    g_waterKind = 0.0f;
    g_waterInfo = glm::vec4(0.0f, 0.0f, 1.45f, 0.0f);
    drawCube(shader, view, projection,
        {0.0f, -0.02f, 0.0f}, {3.0f, 0.08f, riverLen},
        {0.10f, 0.48f, 0.78f}, glm::vec3(0.0f), true, t);

    // Ponds
    g_waterKind = 1.0f;
    for (int i = 0; i < 2; i++)
    {
        const Pond& p = PONDS[i];
        g_waterInfo = glm::vec4(p.x, p.z, p.r, 0.0f);
        cyl(c, tr(p.x, 0.0f, p.z) * sc(p.r * 2.0f, 0.12f, p.r * 2.0f), {0.10f, 0.42f, 0.62f}, MAT_WATER);
    }

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    // Lily pads and lotus flowers sit on the second pond's surface
    for (int i = 0; i < 9; i++)
    {
        float a = i * 2.4f, r = 0.10f + 0.50f * rnd(i + 90);
        glm::vec3 p(PONDS[1].x + r * std::cos(a), 0.065f, PONDS[1].z + r * std::sin(a));
        cyl(c, tr(p) * sc(0.30f, 0.012f, 0.30f), {0.15f, 0.50f, 0.18f}, MAT_LEAF);
        if (i % 3 == 0)
            ball(c, tr(p + glm::vec3(0, 0.05f, 0)) * sc(0.12f, 0.09f, 0.12f), {0.95f, 0.55f, 0.70f});
    }
}

// ---------------------------------------------------------------- shadow map
const int SHADOW_RES = 4096;
GLuint shadowFBO = 0, shadowTex = 0;

void createShadowMap()
{
    glGenFramebuffers(1, &shadowFBO);
    glGenTextures(1, &shadowTex);

    glBindTexture(GL_TEXTURE_2D, shadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SHADOW_RES, SHADOW_RES,
                 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    float border[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);

    glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// ---------------------------------------------------------------- camera
struct OrbitCamera
{
    float yaw, pitch, dist;
    glm::vec3 target;
    bool cinematic;
};

static const OrbitCamera DEFAULT_CAMERA = { 30.0f, 30.0f, 48.0f, {0.0f, 1.0f, 0.0f}, false };
OrbitCamera cam = DEFAULT_CAMERA;
double scrollAccum = 0.0;

void onScroll(GLFWwindow*, double, double yoffset) { scrollAccum += yoffset; }

glm::vec3 cameraPositionOf(const OrbitCamera& c)
{
    float yw = glm::radians(c.yaw), pt = glm::radians(c.pitch);
    return c.target + c.dist * glm::vec3(std::sin(yw) * std::cos(pt),
                                         std::sin(pt),
                                         std::cos(yw) * std::cos(pt));
}

int main()
{
    if (!glfwInit())
    {
        std::cerr << "GLFW initialization failed!\n";
        return -1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);

    GLFWwindow* window = glfwCreateWindow(
        1280, 720,
        "DeltaRescue - Chapter 1: Before the Flood",
        nullptr, nullptr
    );

    if (!window)
    {
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    glfwSetScrollCallback(window, onScroll);

    // Looping village sound (assets/village_ambience.mp3); press M to mute
    audio::start("assets/village_ambience.mp3", 0.6f);

    if (!gladLoadGL((GLADloadfunc)glfwGetProcAddress))
    {
        std::cerr << "GLAD initialization failed!\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_MULTISAMPLE);

    GLuint shader     = createShaderProgram();
    GLuint shadowProg = createShaderProgram("shaders/shadow.vert", "shaders/shadow.frag");
    GLuint skyProg    = createShaderProgram("shaders/sky.vert", "shaders/sky.frag");

    createCube();
    createRoofMesh();
    createSphere();
    createCylinderAndCone();
    createShadowMap();

    GLuint skyVAO;
    glGenVertexArrays(1, &skyVAO);   // sky uses gl_VertexID only

    const float fov = 48.0f;

    // Sun camera: orthographic box covering the whole village
    glm::mat4 lightView = glm::lookAt(SUN_DIR * 60.0f, glm::vec3(0.0f), glm::vec3(0, 1, 0));
    glm::mat4 lightProj = glm::ortho(-28.0f, 28.0f, -28.0f, 28.0f, 1.0f, 140.0f);
    glm::mat4 lightSpace = lightProj * lightView;

    double lastTime = glfwGetTime(), lastCursorX = 0, lastCursorY = 0, fpsTimer = lastTime;
    bool wasDragging = false, cWasDown = false, mWasDown = false;
    int frames = 0;

    while (!glfwWindowShouldClose(window))
    {
        float currentTime = static_cast<float>(glfwGetTime());
        float dt = static_cast<float>(currentTime - lastTime);
        lastTime = currentTime;

        // ---------------------------------------------------- input
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
            glfwSetWindowShouldClose(window, 1);

        if (glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS) cam = DEFAULT_CAMERA;

        bool cDown = glfwGetKey(window, GLFW_KEY_C) == GLFW_PRESS;
        if (cDown && !cWasDown) cam.cinematic = !cam.cinematic;
        cWasDown = cDown;

        bool mDown = glfwGetKey(window, GLFW_KEY_M) == GLFW_PRESS;
        if (mDown && !mWasDown) audio::toggleMute();
        mWasDown = mDown;

        audio::update();

        double cx, cy;
        glfwGetCursorPos(window, &cx, &cy);
        bool dragging = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        if (dragging && wasDragging)
        {
            cam.yaw   -= static_cast<float>(cx - lastCursorX) * 0.25f;
            cam.pitch += static_cast<float>(cy - lastCursorY) * 0.25f;
        }
        wasDragging = dragging;
        lastCursorX = cx; lastCursorY = cy;

        float turn = 60.0f * dt;
        if (glfwGetKey(window, GLFW_KEY_LEFT)  == GLFW_PRESS) cam.yaw -= turn;
        if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) cam.yaw += turn;
        if (glfwGetKey(window, GLFW_KEY_UP)    == GLFW_PRESS) cam.pitch += turn;
        if (glfwGetKey(window, GLFW_KEY_DOWN)  == GLFW_PRESS) cam.pitch -= turn;

        if (cam.cinematic) cam.yaw += 6.0f * dt;

        cam.dist *= static_cast<float>(std::pow(0.92, scrollAccum));
        scrollAccum = 0.0;
        cam.dist  = glm::clamp(cam.dist, 6.0f, 110.0f);
        cam.pitch = glm::clamp(cam.pitch, 3.0f, 85.0f);

        float speed = (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ? 18.0f : 8.0f) * dt;
        float yw = glm::radians(cam.yaw);
        glm::vec3 fwd(-std::sin(yw), 0.0f, -std::cos(yw));
        glm::vec3 right(std::cos(yw), 0.0f, -std::sin(yw));
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) cam.target += fwd * speed;
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) cam.target -= fwd * speed;
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) cam.target += right * speed;
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) cam.target -= right * speed;
        if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) cam.target.y += speed;
        if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) cam.target.y -= speed;
        cam.target.y = glm::clamp(cam.target.y, 0.0f, 12.0f);
        cam.target.x = glm::clamp(cam.target.x, -25.0f, 25.0f);
        cam.target.z = glm::clamp(cam.target.z, -35.0f, 35.0f);

        int fbW, fbH;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        if (fbW < 1 || fbH < 1) { glfwPollEvents(); continue; }

        glm::vec3 cameraPosition = cameraPositionOf(cam);
        g_camPos = cameraPosition;

        glm::mat4 view = glm::lookAt(cameraPosition, cam.target, glm::vec3(0.0f, 1.0f, 0.0f));

        float aspect = static_cast<float>(fbW) / static_cast<float>(fbH);
        glm::mat4 projection = glm::perspective(glm::radians(fov), aspect, 0.1f, 700.0f);

        // ---------------------------------------------------- pass 1: shadow map
        glViewport(0, 0, SHADOW_RES, SHADOW_RES);
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
        glClear(GL_DEPTH_BUFFER_BIT);
        glUseProgram(shadowProg);
        drawScene(shadowProg, lightView, lightProj, currentTime, true);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        // ---------------------------------------------------- pass 2: sky
        glViewport(0, 0, fbW, fbH);
        glClearColor(0.53f, 0.78f, 0.95f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glm::vec3 camFwd   = glm::normalize(cam.target - cameraPosition);
        glm::vec3 camRight = glm::normalize(glm::cross(camFwd, glm::vec3(0, 1, 0)));
        glm::vec3 camUp    = glm::cross(camRight, camFwd);

        glDisable(GL_DEPTH_TEST);
        glUseProgram(skyProg);
        glUniform3fv(uloc(skyProg, "camRight"),   1, glm::value_ptr(camRight));
        glUniform3fv(uloc(skyProg, "camUp"),      1, glm::value_ptr(camUp));
        glUniform3fv(uloc(skyProg, "camForward"), 1, glm::value_ptr(camFwd));
        glUniform1f (uloc(skyProg, "tanHalfFov"), std::tan(glm::radians(fov) * 0.5f));
        glUniform1f (uloc(skyProg, "aspect"),     aspect);
        glUniform1f (uloc(skyProg, "time"),       currentTime);
        glUniform3fv(uloc(skyProg, "lightDir"),   1, glm::value_ptr(SUN_DIR));
        glBindVertexArray(skyVAO);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_DEPTH_TEST);

        // ---------------------------------------------------- pass 3: village
        glUseProgram(shader);

        glUniform3fv(uloc(shader, "cameraPos"), 1, glm::value_ptr(cameraPosition));
        glUniform3fv(uloc(shader, "lightDir"),  1, glm::value_ptr(SUN_DIR));
        glUniformMatrix4fv(uloc(shader, "lightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpace));
        glUniform1i(uloc(shader, "useShadows"), 1);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, shadowTex);
        glUniform1i(uloc(shader, "shadowMap"), 0);

        drawScene(shader, view, projection, currentTime, false);

        // FPS counter in the title bar
        frames++;
        if (currentTime - fpsTimer >= 0.5)
        {
            std::string title = "DeltaRescue - Chapter 1: Before the Flood  |  "
                + std::to_string(static_cast<int>(frames / (currentTime - fpsTimer))) + " FPS";
            glfwSetWindowTitle(window, title.c_str());
            frames = 0;
            fpsTimer = currentTime;
        }

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    glDeleteProgram(shader);
    glDeleteProgram(shadowProg);
    glDeleteProgram(skyProg);

    for (Mesh* m : {&cubeMesh, &roofMesh, &sphereMesh, &cylinderMesh, &coneMesh})
    {
        glDeleteVertexArrays(1, &m->vao);
        glDeleteBuffers(1, &m->vbo);
        glDeleteBuffers(1, &m->ebo);
    }

    glDeleteVertexArrays(1, &skyVAO);
    glDeleteFramebuffers(1, &shadowFBO);
    glDeleteTextures(1, &shadowTex);

    audio::stop();

    glfwDestroyWindow(window);
    glfwTerminate();

    return 0;
}
