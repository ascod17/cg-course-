#define GL_GLEXT_PROTOTYPES
#define GLFW_INCLUDE_GLEXT
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>
#include <algorithm>
#include <cstdio>
#include <vector>

const char* vsSrc = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
uniform mat4 model, view, projection;
out vec3 FragPos;
out vec3 Normal;
out vec2 UV;
void main() {
    FragPos = vec3(model * vec4(aPos, 1.0));
    Normal = mat3(model) * aNormal;
    UV = aUV;
    gl_Position = projection * view * vec4(FragPos, 1.0);
})";

const char* litSrc = R"(#version 330 core
struct Material { sampler2D diffuse; sampler2D specular; vec3 spec; float shininess; };
struct Light {
    vec3 position, direction, ambient, diffuse, specular;
    float constant, linear, quadratic, cutOff, outerCutOff;
};
in vec3 FragPos;
in vec3 Normal;
in vec2 UV;
out vec4 FragColor;
uniform Material material;
uniform Light light;
uniform vec3 viewPos;
uniform bool blinn, useSpecMap, useAtten, spot;

void main() {
    vec3 N = normalize(Normal);
    vec3 L = normalize(light.position - FragPos);
    vec3 V = normalize(viewPos - FragPos);

    float spec = blinn ? pow(max(dot(N, normalize(L + V)), 0.0), material.shininess)
                       : pow(max(dot(V, reflect(-L, N)), 0.0), material.shininess);
    if (dot(N, L) <= 0.0) spec = 0.0;

    vec3 tex = texture(material.diffuse, UV).rgb;
    vec3 ks  = material.spec;
    if (useSpecMap) ks *= texture(material.specular, UV).rgb;

    vec3 ambient  = light.ambient * tex;
    vec3 diffuse  = light.diffuse * max(dot(N, L), 0.0) * tex;
    vec3 specular = light.specular * spec * ks;

    if (spot) {  // ambient-ке intensity қолданылмайды
        float theta = dot(L, normalize(-light.direction));
        float epsilon = light.cutOff - light.outerCutOff;
        float intensity = clamp((theta - light.outerCutOff) / epsilon, 0.0, 1.0);
        diffuse *= intensity;
        specular *= intensity;
    }
    if (useAtten) {  // әлсіреу үш құраушыға да
        float d = length(light.position - FragPos);
        float att = 1.0 / (light.constant + light.linear * d + light.quadratic * d * d);
        ambient *= att;
        diffuse *= att;
        specular *= att;
    }
    FragColor = vec4(ambient + diffuse + specular, 1.0);
})";

const char* lampSrc = R"(#version 330 core
out vec4 FragColor;
void main() { FragColor = vec4(1.0); })";

struct MatPreset { float shininess; glm::vec3 spec; };
const MatPreset row1[5] = {
    {4.0f,   glm::vec3(0.1f)},  // резеңке
    {16.0f,  glm::vec3(0.3f)},  // ағаш
    {32.0f,  glm::vec3(0.6f)},  // пластик
    {128.0f, glm::vec3(0.9f)},  // металл
    {256.0f, glm::vec3(1.0f)},  // хром
};
const float row2z[5] = {-2, -6, -10, -16, -24};

struct { bool blinn = true, specMap = true, atten = true, spot = false, paused = false; float shine = 1; } st;
float yaw = -90, pitch = -15;

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[512]; glGetShaderInfoLog(s, 512, nullptr, log); fprintf(stderr, "%s\n", log); }
    return s;
}

GLuint program(const char* fs) {
    GLuint p = glCreateProgram();
    glAttachShader(p, compile(GL_VERTEX_SHADER, vsSrc));
    glAttachShader(p, compile(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(p);
    return p;
}

void set(GLuint p, const char* n, int v)              { glUniform1i(glGetUniformLocation(p, n), v); }
void set(GLuint p, const char* n, float v)            { glUniform1f(glGetUniformLocation(p, n), v); }
void set(GLuint p, const char* n, const glm::vec3& v) { glUniform3fv(glGetUniformLocation(p, n), 1, glm::value_ptr(v)); }
void set(GLuint p, const char* n, const glm::mat4& m) { glUniformMatrix4fv(glGetUniformLocation(p, n), 1, GL_FALSE, glm::value_ptr(m)); }

GLuint loadTexture(const char* path) {
    int w, h, c;
    stbi_set_flip_vertically_on_load(true);
    unsigned char* data = stbi_load(path, &w, &h, &c, 4);
    if (!data) { fprintf(stderr, "cannot load %s\n", path); return 0; }
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    stbi_image_free(data);
    return t;
}

void onKey(GLFWwindow* win, int key, int, int action, int) {
    if (action != GLFW_PRESS) return;
    switch (key) {
        case GLFW_KEY_B: st.blinn = !st.blinn; break;
        case GLFW_KEY_M: st.specMap = !st.specMap; break;
        case GLFW_KEY_N: st.atten = !st.atten; break;
        case GLFW_KEY_P: st.spot = !st.spot; break;
        case GLFW_KEY_SPACE: st.paused = !st.paused; break;
        case GLFW_KEY_LEFT_BRACKET:  st.shine = std::max(0.5f, st.shine * 0.5f); break;
        case GLFW_KEY_RIGHT_BRACKET: st.shine = std::min(4.0f, st.shine * 2.0f); break;
        case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(win, true); break;
    }
}

void onMouse(GLFWwindow* win, double x, double y) {  // тек оң батырма басулы кезде бұрылады
    static double lastX = x, lastY = y;
    if (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) {
        yaw += 0.15f * float(x - lastX);
        pitch = glm::clamp(pitch + 0.15f * float(lastY - y), -89.0f, 89.0f);
    }
    lastX = x;
    lastY = y;
}

std::vector<float> cubeVertices() {  // pos(3) normal(3) uv(2), 36 төбе
    const glm::vec3 faces[6][3] = {  // нормаль, u, v  (u × v = нормаль)
        {{ 1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{ 0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{ 0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{ 0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{ 0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
    };
    const glm::vec2 corners[6] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
    std::vector<float> v;
    for (auto& [n, u, b] : faces)
        for (const glm::vec2& c : corners) {
            glm::vec3 p = 0.5f * (n + c.x * u + c.y * b);
            v.insert(v.end(), {p.x, p.y, p.z, n.x, n.y, n.z, (c.x + 1) / 2, (c.y + 1) / 2});
        }
    return v;
}

int main() {
    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* win = glfwCreateWindow(1280, 720, "week14", nullptr, nullptr);
    glfwMakeContextCurrent(win);
    glfwSetKeyCallback(win, onKey);
    glfwSetCursorPosCallback(win, onMouse);
    glEnable(GL_DEPTH_TEST);

    // Бір VAO барлық кубқа: айырмашылық тек model мен материалда
    std::vector<float> verts = cubeVertices();
    GLuint vao, vbo;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(float), verts.data(), GL_STATIC_DRAW);
    const int sizes[3] = {3, 3, 2};
    for (int i = 0, off = 0; i < 3; off += sizes[i++]) {
        glVertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(off * sizeof(float)));
        glEnableVertexAttribArray(i);
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, loadTexture("assets/container.png"));
    glActiveTexture(GL_TEXTURE1);  // жылтырлық картасы — екінші бірлік
    glBindTexture(GL_TEXTURE_2D, loadTexture("assets/container_specular.png"));

    GLuint lit = program(litSrc), lamp = program(lampSrc);
    glm::mat4 projection = glm::perspective(glm::radians(45.0f), 1280.0f / 720.0f, 0.1f, 100.0f);

    glUseProgram(lit);
    set(lit, "projection", projection);
    set(lit, "material.diffuse", 0);
    set(lit, "material.specular", 1);
    set(lit, "light.ambient", glm::vec3(0.15f));
    set(lit, "light.diffuse", glm::vec3(0.8f));
    set(lit, "light.specular", glm::vec3(1.0f));
    set(lit, "light.constant", 1.0f);
    set(lit, "light.linear", 0.09f);
    set(lit, "light.quadratic", 0.032f);
    set(lit, "light.cutOff", glm::cos(glm::radians(12.5f)));
    set(lit, "light.outerCutOff", glm::cos(glm::radians(17.5f)));
    glUseProgram(lamp);
    set(lamp, "projection", projection);

    glm::vec3 camPos(0, 3, 9);
    float t = 0, last = glfwGetTime();
    while (!glfwWindowShouldClose(win)) {
        float now = glfwGetTime(), dt = now - last;
        last = now;
        if (!st.paused) t += dt;

        glm::vec3 front = glm::normalize(glm::vec3(
            cos(glm::radians(yaw)) * cos(glm::radians(pitch)),
            sin(glm::radians(pitch)),
            sin(glm::radians(yaw)) * cos(glm::radians(pitch))));
        glm::vec3 right = glm::normalize(glm::cross(front, glm::vec3(0, 1, 0)));
        float speed = 2.5f * dt;
        if (glfwGetKey(win, GLFW_KEY_W)) camPos += speed * front;
        if (glfwGetKey(win, GLFW_KEY_S)) camPos -= speed * front;
        if (glfwGetKey(win, GLFW_KEY_A)) camPos -= speed * right;
        if (glfwGetKey(win, GLFW_KEY_D)) camPos += speed * right;
        glm::mat4 view = glm::lookAt(camPos, camPos + front, glm::vec3(0, 1, 0));

        glm::vec3 lightPos(4.5f * sin(0.5f * t), 2.0f, 2.0f);  // 1-қатар бойымен жүреді

        char title[128];
        snprintf(title, sizeof title, "week14 | B: %s | M: %s | N: %s | P: %s | shininess x%.1f",
                 st.blinn ? "Blinn-Phong" : "Phong", st.specMap ? "on" : "off",
                 st.atten ? "on" : "off", st.spot ? "spot" : "point", st.shine);
        glfwSetWindowTitle(win, title);

        glClearColor(0.05f, 0.05f, 0.07f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glBindVertexArray(vao);

        glUseProgram(lit);
        set(lit, "view", view);
        set(lit, "viewPos", camPos);  // әр кадрда жаңарады
        set(lit, "light.position", lightPos);
        set(lit, "light.direction", glm::normalize(-lightPos));  // сахна ортасына (0,0,0)
        set(lit, "blinn", int(st.blinn));
        set(lit, "useSpecMap", int(st.specMap));
        set(lit, "useAtten", int(st.atten));
        set(lit, "spot", int(st.spot));

        auto drawCube = [&](glm::vec3 pos, const MatPreset& m) {
            set(lit, "model", glm::translate(glm::mat4(1), pos));
            set(lit, "material.shininess", m.shininess * st.shine);
            set(lit, "material.spec", m.spec);
            glDrawArrays(GL_TRIANGLES, 0, 36);
        };
        for (int i = 0; i < 5; i++) drawCube({-4.0f + 2 * i, 0, 0}, row1[i]);  // материал қатары
        for (float z : row2z) drawCube({0, -2.5f, z}, row1[2]);              // қашықтық қатары

        glUseProgram(lamp);
        set(lamp, "view", view);
        set(lamp, "model", glm::scale(glm::translate(glm::mat4(1), lightPos), glm::vec3(0.2f)));
        glDrawArrays(GL_TRIANGLES, 0, 36);

        glfwSwapBuffers(win);
        glfwPollEvents();
    }
    glfwTerminate();
}
