#define GL_GLEXT_PROTOTYPES
#define GLFW_INCLUDE_GLEXT
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#define STB_IMAGE_IMPLEMENTATION
#include "external/stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "external/stb/stb_image_write.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifndef ASSET_DIR
#define ASSET_DIR "assets"
#endif
#ifndef SHOT_DIR
#define SHOT_DIR "screenshots"
#endif

const unsigned int SCR_WIDTH  = 1280;
const unsigned int SCR_HEIGHT = 720;

glm::vec3 camPos   = glm::vec3(1.8f, 1.6f, 4.0f);
glm::vec3 camFront = glm::vec3(0.0f, 0.0f, -1.0f);
glm::vec3 camUp    = glm::vec3(0.0f, 1.0f, 0.0f);
float yaw = -110.0f, pitch = -15.0f;
float lastX = SCR_WIDTH / 2.0f, lastY = SCR_HEIGHT / 2.0f;
bool firstMouse = true;

void updateFront() {
    glm::vec3 f;
    f.x = cos(glm::radians(yaw)) * cos(glm::radians(pitch));
    f.y = sin(glm::radians(pitch));
    f.z = sin(glm::radians(yaw)) * cos(glm::radians(pitch));
    camFront = glm::normalize(f);
}

void lookAtTarget(glm::vec3 pos, glm::vec3 target) {
    camPos = pos;
    glm::vec3 f = glm::normalize(target - pos);
    pitch = glm::degrees(asin(f.y));
    yaw   = glm::degrees(atan2(f.z, f.x));
    updateFront();
}

struct MaterialPreset { const char* name; glm::vec3 specular; float shininess; };
const MaterialPreset PRESETS[3] = {
    { "rubber",  glm::vec3(0.1f), 4.0f   },
    { "plastic", glm::vec3(0.6f), 32.0f  },
    { "chrome",  glm::vec3(1.0f), 128.0f },
};

struct AttSet { const char* name; float Kc, Kl, Kq; };
const AttSet ATT[4] = {
    { "base(50)", 1.0f, 0.09f,  0.032f  },
    { "7",        1.0f, 0.7f,   1.8f    },
    { "20",       1.0f, 0.22f,  0.20f   },
    { "100",      1.0f, 0.045f, 0.0075f },
};
const char* SPEC_NAMES[3] = { "map", "no-map", "inverted" };

struct State {
    bool  useBlinn    = true;
    float shininess   = 32.0f;
    glm::vec3 matSpecular = glm::vec3(1.0f);
    int   preset      = -1;
    int   att         = 0;
    int   specMode    = 0;
    bool  colorLight  = false;
    bool  secondLight = false;
    bool  spotlight   = false;
    bool  paused      = false;
    float lightTime   = 0.0f;
} S;

glm::vec3 lightPosAt(float t) {
    return glm::vec3(2.0f * sin(t * 0.7f),
                     1.0f + 0.5f * sin(t * 0.4f),
                     2.0f * cos(t * 0.7f));
}
glm::vec3 light2PosAt(float t) {
    return glm::vec3(-2.2f * sin(t * 0.5f + 1.5f), 1.2f, -2.2f * cos(t * 0.5f + 1.5f));
}

const char* sceneVS = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTexCoord;

out vec3 FragPos;
out vec3 Normal;
out vec2 vTexCoord;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform vec2 uvScale;

void main() {
    FragPos   = vec3(model * vec4(aPos, 1.0));
    Normal    = mat3(transpose(inverse(model))) * aNormal;
    vTexCoord = aTexCoord * uvScale;
    gl_Position = projection * view * vec4(FragPos, 1.0);
}
)";

const char* sceneFS = R"(
#version 330 core
struct Material {
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
    float shininess;
};

struct Light {
    vec3 position;
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
    float Kc, Kl, Kq;
};

in vec3 FragPos;
in vec3 Normal;
in vec2 vTexCoord;
out vec4 FragColor;

uniform Material material;
uniform Light light;
uniform Light light2;
uniform bool useLight2;

uniform sampler2D diffuseMap;
uniform sampler2D specularMap;
uniform vec3 viewPos;
uniform bool useBlinn;
uniform int  specMode;

uniform bool  spotOn;
uniform vec3  spotPos;
uniform vec3  spotDir;
uniform float spotCutOff;
uniform float spotOuterCutOff;

vec3 specMapValue() {
    vec3 m = texture(specularMap, vTexCoord).rgb;
    if (specMode == 1) return vec3(1.0);
    if (specMode == 2) return vec3(1.0) - m;
    return m;
}

vec3 calcLight(Light L, vec3 norm, vec3 viewDir, vec3 texColor, vec3 specMap, float cone) {
    vec3 lightDir = normalize(L.position - FragPos);

    vec3 ambient = L.ambient * material.ambient * texColor;

    float diff = max(dot(norm, lightDir), 0.0);
    vec3 diffuse = L.diffuse * (diff * material.diffuse) * texColor;

    float spec;
    if (useBlinn) {
        vec3 halfway = normalize(lightDir + viewDir);
        spec = pow(max(dot(norm, halfway), 0.0), material.shininess);
    } else {
        vec3 reflectDir = reflect(-lightDir, norm);
        spec = pow(max(dot(reflectDir, viewDir), 0.0), material.shininess);
    }
    if (diff <= 0.0) spec = 0.0;
    vec3 specular = L.specular * spec * material.specular * specMap;

    float d   = length(L.position - FragPos);
    float att = 1.0 / (L.Kc + L.Kl * d + L.Kq * d * d);
    ambient  *= att;
    diffuse  *= att * cone;
    specular *= att * cone;

    return ambient + diffuse + specular;
}

void main() {
    vec3 norm    = normalize(Normal);
    vec3 viewDir = normalize(viewPos - FragPos);
    vec3 texColor = texture(diffuseMap, vTexCoord).rgb;
    vec3 specMap  = specMapValue();

    vec3 result = calcLight(light, norm, viewDir, texColor, specMap, 1.0);
    if (useLight2)
        result += calcLight(light2, norm, viewDir, texColor, specMap, 1.0);

    if (spotOn) {
        Light sp;
        sp.position = spotPos;
        sp.ambient  = vec3(0.0);
        sp.diffuse  = vec3(1.0, 0.95, 0.8);
        sp.specular = vec3(1.0);
        sp.Kc = 1.0; sp.Kl = 0.045; sp.Kq = 0.0075;
        vec3 lightDir = normalize(spotPos - FragPos);
        float theta = dot(lightDir, normalize(-spotDir));
        float cone = smoothstep(spotOuterCutOff, spotCutOff, theta);
        result += calcLight(sp, norm, viewDir, texColor, specMap, cone);
    }

    FragColor = vec4(result, 1.0);
}
)";

const char* lampVS = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
void main() { gl_Position = projection * view * model * vec4(aPos, 1.0); }
)";

const char* lampFS = R"(
#version 330 core
out vec4 FragColor;
uniform vec3 lampColor;
void main() { FragColor = vec4(lampColor, 1.0); }
)";

unsigned int compileShader(GLenum type, const char* src) {
    unsigned int s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    int ok; char log[1024];
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { glGetShaderInfoLog(s, 1024, nullptr, log); printf("Шейдер қатесі:\n%s\n", log); }
    return s;
}

unsigned int createProgram(const char* vsSrc, const char* fsSrc) {
    unsigned int vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    unsigned int fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
    unsigned int p = glCreateProgram();
    glAttachShader(p, vs); glAttachShader(p, fs);
    glLinkProgram(p);
    int ok; char log[1024];
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glGetProgramInfoLog(p, 1024, nullptr, log); printf("Link қатесі:\n%s\n", log); }
    glDeleteShader(vs); glDeleteShader(fs);
    return p;
}

void setVec3(unsigned int p, const char* n, glm::vec3 v) { glUniform3fv(glGetUniformLocation(p, n), 1, glm::value_ptr(v)); }
void setF(unsigned int p, const char* n, float v)        { glUniform1f(glGetUniformLocation(p, n), v); }
void setI(unsigned int p, const char* n, int v)          { glUniform1i(glGetUniformLocation(p, n), v); }
void setMat(unsigned int p, const char* n, const glm::mat4& m) {
    glUniformMatrix4fv(glGetUniformLocation(p, n), 1, GL_FALSE, glm::value_ptr(m));
}

unsigned int loadTexture(const char* path) {
    unsigned int tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    stbi_set_flip_vertically_on_load(true);
    int w, h, n;
    unsigned char* data = stbi_load(path, &w, &h, &n, 0);
    if (!data) { printf("Текстура жүктелмеді: %s\n", path); return tex; }
    GLenum fmt = (n == 4) ? GL_RGBA : (n == 1 ? GL_RED : GL_RGB);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, fmt, GL_UNSIGNED_BYTE, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    stbi_image_free(data);
    printf("Жүктелді: %s (%dx%d, %d арна)\n", path, w, h, n);
    return tex;
}

void saveScreenshot(const std::string& path, int w, int h) {
    std::vector<unsigned char> px(w * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    stbi_flip_vertically_on_write(1);
    if (stbi_write_png(path.c_str(), w, h, 3, px.data(), w * 3))
        printf("Сақталды: %s\n", path.c_str());
    else
        printf("Сақталмады: %s (screenshots/ бумасы бар ма?)\n", path.c_str());
}

float vertices[] = {
    -0.5f,-0.5f,-0.5f,  0,0,-1,  1,0,   0.5f, 0.5f,-0.5f,  0,0,-1,  0,1,   0.5f,-0.5f,-0.5f,  0,0,-1,  0,0,
     0.5f, 0.5f,-0.5f,  0,0,-1,  0,1,  -0.5f,-0.5f,-0.5f,  0,0,-1,  1,0,  -0.5f, 0.5f,-0.5f,  0,0,-1,  1,1,
    -0.5f,-0.5f, 0.5f,  0,0,1,   0,0,   0.5f,-0.5f, 0.5f,  0,0,1,   1,0,   0.5f, 0.5f, 0.5f,  0,0,1,   1,1,
     0.5f, 0.5f, 0.5f,  0,0,1,   1,1,  -0.5f, 0.5f, 0.5f,  0,0,1,   0,1,  -0.5f,-0.5f, 0.5f,  0,0,1,   0,0,
    -0.5f, 0.5f, 0.5f, -1,0,0,   1,1,  -0.5f, 0.5f,-0.5f, -1,0,0,   0,1,  -0.5f,-0.5f,-0.5f, -1,0,0,   0,0,
    -0.5f,-0.5f,-0.5f, -1,0,0,   0,0,  -0.5f,-0.5f, 0.5f, -1,0,0,   1,0,  -0.5f, 0.5f, 0.5f, -1,0,0,   1,1,
     0.5f, 0.5f, 0.5f,  1,0,0,   0,1,   0.5f,-0.5f,-0.5f,  1,0,0,   1,0,   0.5f, 0.5f,-0.5f,  1,0,0,   1,1,
     0.5f,-0.5f,-0.5f,  1,0,0,   1,0,   0.5f, 0.5f, 0.5f,  1,0,0,   0,1,   0.5f,-0.5f, 0.5f,  1,0,0,   0,0,
    -0.5f,-0.5f,-0.5f,  0,-1,0,  0,0,   0.5f,-0.5f,-0.5f,  0,-1,0,  1,0,   0.5f,-0.5f, 0.5f,  0,-1,0,  1,1,
     0.5f,-0.5f, 0.5f,  0,-1,0,  1,1,  -0.5f,-0.5f, 0.5f,  0,-1,0,  0,1,  -0.5f,-0.5f,-0.5f,  0,-1,0,  0,0,
    -0.5f, 0.5f,-0.5f,  0,1,0,   0,1,   0.5f, 0.5f, 0.5f,  0,1,0,   1,0,   0.5f, 0.5f,-0.5f,  0,1,0,   1,1,
     0.5f, 0.5f, 0.5f,  0,1,0,   1,0,  -0.5f, 0.5f,-0.5f,  0,1,0,   0,1,  -0.5f, 0.5f, 0.5f,  0,1,0,   0,0,
};

const glm::vec3 cubePositions[] = {
    glm::vec3( 0.0f, 0.0f,   0.0f),
    glm::vec3( 1.2f, 0.0f,  -3.5f),
    glm::vec3(-1.4f, 0.0f,  -8.0f),
    glm::vec3( 1.6f, 0.0f, -13.0f),
    glm::vec3(-1.6f, 0.0f, -18.0f),
    glm::vec3( 1.8f, 0.0f, -24.0f),
    glm::vec3(-1.8f, 0.0f, -29.0f),
    glm::vec3( 1.8f, 0.0f, -35.0f),
    glm::vec3( 0.0f, 0.0f, -40.0f),
};
const int NUM_CUBES = sizeof(cubePositions) / sizeof(cubePositions[0]);

unsigned int sceneShader, lampShader, VAO, VBO, lampVAO, diffuseTex, specularTex;

void renderScene(float aspect, float t, glm::vec3 lightPos) {
    glm::mat4 projection = glm::perspective(glm::radians(45.0f), aspect, 0.1f, 100.0f);
    glm::mat4 view = glm::lookAt(camPos, camPos + camFront, camUp);

    glm::vec3 lightColor(1.0f);
    if (S.colorLight)
        lightColor = glm::vec3(0.6f + 0.4f * sin(t * 2.0f),
                               0.6f + 0.4f * sin(t * 0.7f + 2.0f),
                               0.6f + 0.4f * sin(t * 1.3f + 4.0f));

    glUseProgram(sceneShader);
    setMat(sceneShader, "projection", projection);
    setMat(sceneShader, "view", view);
    setVec3(sceneShader, "viewPos", camPos);

    setVec3(sceneShader, "material.ambient",  glm::vec3(1.0f));
    setVec3(sceneShader, "material.diffuse",  glm::vec3(1.0f));
    setVec3(sceneShader, "material.specular", S.matSpecular);
    setF   (sceneShader, "material.shininess", S.shininess);

    setVec3(sceneShader, "light.position", lightPos);
    setVec3(sceneShader, "light.ambient",  glm::vec3(0.2f) * lightColor);
    setVec3(sceneShader, "light.diffuse",  glm::vec3(0.8f) * lightColor);
    setVec3(sceneShader, "light.specular", glm::vec3(1.0f) * lightColor);
    setF(sceneShader, "light.Kc", ATT[S.att].Kc);
    setF(sceneShader, "light.Kl", ATT[S.att].Kl);
    setF(sceneShader, "light.Kq", ATT[S.att].Kq);

    glm::vec3 l2 = light2PosAt(t);
    setI(sceneShader, "useLight2", S.secondLight);
    if (S.secondLight) {
        glm::vec3 red(1.0f, 0.25f, 0.2f), blue(0.2f, 0.4f, 1.0f);
        setVec3(sceneShader, "light.ambient",  0.15f * red);
        setVec3(sceneShader, "light.diffuse",  0.8f  * red);
        setVec3(sceneShader, "light.specular", red);
        setVec3(sceneShader, "light2.position", l2);
        setVec3(sceneShader, "light2.ambient",  0.15f * blue);
        setVec3(sceneShader, "light2.diffuse",  0.8f  * blue);
        setVec3(sceneShader, "light2.specular", blue);
        setF(sceneShader, "light2.Kc", ATT[S.att].Kc);
        setF(sceneShader, "light2.Kl", ATT[S.att].Kl);
        setF(sceneShader, "light2.Kq", ATT[S.att].Kq);
    }

    setI(sceneShader, "spotOn", S.spotlight);
    setVec3(sceneShader, "spotPos", camPos);
    setVec3(sceneShader, "spotDir", camFront);
    setF(sceneShader, "spotCutOff",      cos(glm::radians(12.5f)));
    setF(sceneShader, "spotOuterCutOff", cos(glm::radians(17.5f)));

    setI(sceneShader, "useBlinn", S.useBlinn);
    setI(sceneShader, "specMode", S.specMode);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, diffuseTex);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, specularTex);

    glBindVertexArray(VAO);

    glm::mat4 floor = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -0.55f, -18.0f));
    floor = glm::scale(floor, glm::vec3(14.0f, 0.1f, 50.0f));
    setMat(sceneShader, "model", floor);
    glUniform2f(glGetUniformLocation(sceneShader, "uvScale"), 4.0f, 14.0f);
    glDrawArrays(GL_TRIANGLES, 0, 36);

    glUniform2f(glGetUniformLocation(sceneShader, "uvScale"), 1.0f, 1.0f);
    for (int i = 0; i < NUM_CUBES; i++) {
        glm::mat4 model = glm::translate(glm::mat4(1.0f), cubePositions[i]);
        model = glm::rotate(model, glm::radians(25.0f * i), glm::vec3(0.0f, 1.0f, 0.0f));
        setMat(sceneShader, "model", model);
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }

    glUseProgram(lampShader);
    setMat(lampShader, "projection", projection);
    setMat(lampShader, "view", view);
    glBindVertexArray(lampVAO);

    glm::mat4 lampModel = glm::translate(glm::mat4(1.0f), lightPos);
    lampModel = glm::scale(lampModel, glm::vec3(0.12f));
    setMat(lampShader, "model", lampModel);
    setVec3(lampShader, "lampColor", S.secondLight ? glm::vec3(1.0f, 0.3f, 0.25f) : lightColor);
    glDrawArrays(GL_TRIANGLES, 0, 36);

    if (S.secondLight) {
        lampModel = glm::scale(glm::translate(glm::mat4(1.0f), l2), glm::vec3(0.12f));
        setMat(lampShader, "model", lampModel);
        setVec3(lampShader, "lampColor", glm::vec3(0.3f, 0.5f, 1.0f));
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }
}

void clearFrame() {
    glClearColor(0.05f, 0.05f, 0.07f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void resetState() { S = State(); S.paused = true; }

void makeScreenshots(GLFWwindow* window) {
    int w, h;
    glfwGetFramebufferSize(window, &w, &h);
    float aspect = (float)w / (float)h;
    std::string dir = SHOT_DIR;

    auto shot = [&](const char* name, glm::vec3 lightPos) {
        clearFrame();
        renderScene(aspect, 0.0f, lightPos);
        saveScreenshot(dir + "/" + name, w, h);
        glfwSwapBuffers(window);
    };

    const glm::vec3 facePos(0.8f, 0.15f, 2.6f), faceTarget(-0.1f, 0.0f, 0.0f);
    const glm::vec3 faceLight(-0.45f, 0.1f, 1.5f);

    resetState(); lookAtTarget(facePos, faceTarget);
    shot("01-basic.png", faceLight);

    resetState(); S.shininess = 8.0f; S.specMode = 1;
    lookAtTarget(glm::vec3(0.0f, -0.1f, 6.0f), glm::vec3(0.0f, -0.5f, 0.0f));
    {
        glm::vec3 lp(0.0f, -0.3f, 3.2f);
        S.useBlinn = false; shot("02-phong.png", lp);
        S.useBlinn = true;  shot("03-blinn.png", lp);
    }

    resetState();
    lookAtTarget(glm::vec3(0.0f, 1.3f, 6.0f), glm::vec3(0.0f, -0.5f, 0.5f));
    {
        glm::vec3 lp(0.0f, 0.4f, 1.5f);
        S.shininess = 2.0f;   shot("04-shin-2.png",   lp);
        S.shininess = 32.0f;  shot("05-shin-32.png",  lp);
        S.shininess = 256.0f; shot("06-shin-256.png", lp);
    }

    resetState(); lookAtTarget(glm::vec3(0.0f, 4.0f, 4.0f), glm::vec3(0.0f, 0.0f, 0.0f));
    clearFrame();
    const float ts[3] = { 0.3f, 2.6f, 5.2f };
    for (int i = 0; i < 3; i++) {
        glViewport(i * w / 3, 0, w / 3, h);
        renderScene(aspect / 3.0f, ts[i], lightPosAt(ts[i]));
    }
    glViewport(0, 0, w, h);
    saveScreenshot(dir + "/07-light-moving.png", w, h);
    glfwSwapBuffers(window);

    resetState(); lookAtTarget(glm::vec3(0.0f, 3.0f, 5.0f), glm::vec3(0.0f, 0.0f, -14.0f));
    {
        glm::vec3 lp(0.5f, 0.8f, -1.8f);
        S.att = 1; shot("08-att-7.png",   lp);
        S.att = 2; shot("08b-att-20.png", lp);
        S.att = 3; shot("09-att-100.png", lp);
    }

    resetState(); lookAtTarget(facePos, faceTarget);
    S.specMode = 1; shot("10-no-specmap.png",       faceLight);
    S.specMode = 2; shot("11-inverted-specmap.png", faceLight);

    resetState(); lookAtTarget(facePos, faceTarget);
    S.preset = 2; S.matSpecular = PRESETS[2].specular; S.shininess = PRESETS[2].shininess;
    shot("12-extra-chrome.png", faceLight);
    resetState(); lookAtTarget(glm::vec3(0.0f, 2.6f, 4.0f), faceTarget);
    S.secondLight = true;
    {
        clearFrame();
        renderScene(aspect, 1.2f, glm::vec3(1.8f, 1.0f, 1.0f));
        saveScreenshot(dir + "/13-extra-two-lights.png", w, h);
        glfwSwapBuffers(window);
    }
    resetState(); lookAtTarget(glm::vec3(0.0f, 1.2f, 3.5f), glm::vec3(0.6f, 0.0f, -6.0f));
    S.spotlight = true; S.att = 1; shot("14-extra-spotlight.png", glm::vec3(0.0f, 1.0f, 2.0f));
}

float deltaTime = 0.0f, lastFrame = 0.0f;

void framebuffer_size_callback(GLFWwindow*, int width, int height) { glViewport(0, 0, width, height); }

bool  mouseLook   = true;
float mouseSens   = 0.05f;

void mouse_callback(GLFWwindow*, double xposIn, double yposIn) {
    float xpos = (float)xposIn, ypos = (float)yposIn;
    if (firstMouse || !mouseLook) { lastX = xpos; lastY = ypos; firstMouse = false; return; }
    float dx = xpos - lastX;
    float dy = lastY - ypos;
    lastX = xpos; lastY = ypos;
    if (fabs(dx) > 80.0f || fabs(dy) > 80.0f) return;
    yaw += dx * mouseSens;
    pitch = std::max(-89.0f, std::min(89.0f, pitch + dy * mouseSens));
    updateFront();
}

bool screenshotRequested = false;

void key_callback(GLFWwindow* window, int key, int, int action, int) {
    if (action != GLFW_PRESS) return;
    switch (key) {
        case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(window, true); break;
        case GLFW_KEY_0: S.att = 0; break;
        case GLFW_KEY_1: S.att = 1; break;
        case GLFW_KEY_2: S.att = 2; break;
        case GLFW_KEY_3: S.att = 3; break;
        case GLFW_KEY_M: S.specMode = (S.specMode + 1) % 3; break;
        case GLFW_KEY_F1: case GLFW_KEY_F2: case GLFW_KEY_F3: {
            int i = key - GLFW_KEY_F1;
            S.preset = i; S.matSpecular = PRESETS[i].specular; S.shininess = PRESETS[i].shininess;
            break;
        }
        case GLFW_KEY_C: S.colorLight  = !S.colorLight;  break;
        case GLFW_KEY_G: S.secondLight = !S.secondLight; break;
        case GLFW_KEY_F: S.spotlight   = !S.spotlight;   break;
        case GLFW_KEY_SPACE: S.paused  = !S.paused;      break;
        case GLFW_KEY_F12: screenshotRequested = true;   break;
        case GLFW_KEY_TAB:
            mouseLook = !mouseLook;
            glfwSetInputMode(window, GLFW_CURSOR, mouseLook ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
            firstMouse = true;
            break;
        case GLFW_KEY_EQUAL: mouseSens = std::min(0.3f,  mouseSens * 1.5f); break;
        case GLFW_KEY_MINUS: mouseSens = std::max(0.01f, mouseSens / 1.5f); break;
        default: break;
    }
}

bool bWas = false;

void processInput(GLFWwindow* window, float dt) {
    bool bNow = glfwGetKey(window, GLFW_KEY_B) == GLFW_PRESS;
    if (bNow && !bWas) S.useBlinn = !S.useBlinn;
    bWas = bNow;

    if (glfwGetKey(window, GLFW_KEY_RIGHT_BRACKET) == GLFW_PRESS)
        S.shininess = std::min(256.0f, S.shininess * (1.0f + 1.5f * dt));
    if (glfwGetKey(window, GLFW_KEY_LEFT_BRACKET) == GLFW_PRESS)
        S.shininess = std::max(2.0f, S.shininess / (1.0f + 1.5f * dt));

    float speed = 3.0f * dt;
    glm::vec3 right = glm::normalize(glm::cross(camFront, camUp));
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) camPos += speed * camFront;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) camPos -= speed * camFront;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) camPos -= speed * right;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) camPos += speed * right;
    if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) camPos += speed * camUp;
    if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) camPos -= speed * camUp;

    float turn = 70.0f * dt;
    bool turned = false;
    if (glfwGetKey(window, GLFW_KEY_LEFT)  == GLFW_PRESS) { yaw -= turn; turned = true; }
    if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) { yaw += turn; turned = true; }
    if (glfwGetKey(window, GLFW_KEY_UP)    == GLFW_PRESS) { pitch = std::min( 89.0f, pitch + turn); turned = true; }
    if (glfwGetKey(window, GLFW_KEY_DOWN)  == GLFW_PRESS) { pitch = std::max(-89.0f, pitch - turn); turned = true; }
    if (turned) updateFront();
}

void updateTitle(GLFWwindow* window) {
    char title[256];
    snprintf(title, sizeof(title),
             "Week 14 | %s | shininess = %.1f | att = %s | spec = %s | material = %s%s%s%s",
             S.useBlinn ? "Blinn-Phong" : "Phong", S.shininess, ATT[S.att].name,
             SPEC_NAMES[S.specMode], S.preset < 0 ? "default" : PRESETS[S.preset].name,
             S.colorLight ? " | color" : "", S.secondLight ? " | 2 lights" : "",
             S.spotlight ? " | spot" : "");
    glfwSetWindowTitle(window, title);
}

int main(int argc, char** argv) {
    bool shotsMode = (argc > 1 && strcmp(argv[1], "--shots") == 0);

    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_RESIZABLE, shotsMode ? GLFW_FALSE : GLFW_TRUE);

    GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "Week 14", nullptr, nullptr);
    if (!window) { printf("Терезе ашылмады\n"); glfwTerminate(); return -1; }
    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    if (!shotsMode) {
        glfwSetCursorPosCallback(window, mouse_callback);
        glfwSetKeyCallback(window, key_callback);
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    sceneShader = createProgram(sceneVS, sceneFS);
    lampShader  = createProgram(lampVS, lampFS);

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);

    glGenVertexArrays(1, &lampVAO);
    glBindVertexArray(lampVAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    diffuseTex  = loadTexture((std::string(ASSET_DIR) + "/container.png").c_str());
    unsigned int specTexId = loadTexture((std::string(ASSET_DIR) + "/container_specular.png").c_str());
    specularTex = specTexId;

    glUseProgram(sceneShader);
    glUniform1i(glGetUniformLocation(sceneShader, "diffuseMap"), 0);
    glUniform1i(glGetUniformLocation(sceneShader, "specularMap"), 1);

    if (shotsMode) {
        makeScreenshots(window);
        glfwTerminate();
        return 0;
    }

    updateFront();
    int shotCounter = 1;
    while (!glfwWindowShouldClose(window)) {
        float now = (float)glfwGetTime();
        deltaTime = now - lastFrame;
        lastFrame = now;
        if (!S.paused) S.lightTime += deltaTime;

        processInput(window, deltaTime);
        updateTitle(window);

        int w, h;
        glfwGetFramebufferSize(window, &w, &h);
        if (h == 0) h = 1;

        float t = S.lightTime;
        glm::vec3 lightPos(
            2.0f * sin(t * 0.7f),
            1.0f + 0.5f * sin(t * 0.4f),
            2.0f * cos(t * 0.7f));

        clearFrame();
        renderScene((float)w / (float)h, t, lightPos);

        if (screenshotRequested) {
            char name[64];
            snprintf(name, sizeof(name), "/shot-%02d.png", shotCounter++);
            saveScreenshot(std::string(SHOT_DIR) + name, w, h);
            screenshotRequested = false;
        }

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    glDeleteVertexArrays(1, &VAO);
    glDeleteVertexArrays(1, &lampVAO);
    glDeleteBuffers(1, &VBO);
    glDeleteTextures(1, &diffuseTex);
    glDeleteTextures(1, &specularTex);
    glDeleteProgram(sceneShader);
    glDeleteProgram(lampShader);
    glfwTerminate();
    return 0;
}
