#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>
#include <atomic>
#include <cmath>
#include <algorithm>
#include <iostream>
#include <iterator>

constexpr int MAX_VOICES = 8;
constexpr float PI = 3.14159265359f;
enum Wave { Sine, Triangle, Saw, Square };
struct Oscillator {
    float phase = 0;
    float next(Wave wave, float frequency, float sr) {
        float p = phase;
        phase += frequency / sr;
        phase -= std::floor(phase);
        switch (wave) {
        case Sine:
            return std::sin(2 * PI * p);
        case Triangle:
            return 1 - 4 * std::abs(p - 0.5f);
        case Saw:
            return 2 * p - 1;
        case Square:
            return p < 0.5f ? 1.f : -1.f;
        }
        return 0;
    }
};
struct Patch {
    Wave a, b;
    float blend, cents, attack, decay, sustain, release;
};
constexpr Patch patches[] = {{Sine, Sine, 0, 0, .01f, .1f, 1, .12f},
                             {Saw, Saw, .5f, 9, .03f, .2f, .75f, .25f},
                             {Square, Triangle, .35f, 0, .005f, .15f, .4f, .1f},
                             {Triangle, Sine, .5f, 7, .3f, .4f, .8f, .7f}};
struct Envelope {
    enum Stage { Idle, Attack, Decay, Sustain, Release } stage = Idle;
    float level = 0, releaseStep = 0;
    void on() { stage = Attack; }
    void off(const Patch& p, float sr) {
        if (stage == Idle || stage == Release)
            return;
        releaseStep = level / std::max(1.f, p.release * sr);
        stage = Release;
    }
    float next(const Patch& p, float sr) {
        switch (stage) {
        case Idle:
            return 0;
        case Attack:
            level += 1 / std::max(1.f, p.attack * sr);
            if (level >= 1) {
                level = 1;
                stage = Decay;
            }
            break;
        case Decay:
            level -= (1 - p.sustain) / std::max(1.f, p.decay * sr);
            if (level <= p.sustain) {
                level = p.sustain;
                stage = Sustain;
            }
            break;
        case Sustain:
            break;
        case Release:
            level -= releaseStep;
            if (level <= 0) {
                level = 0;
                stage = Idle;
            }
            break;
        }
        return level;
    }
};
struct Voice {
    int key = -1;
    float freq = 0;
    Oscillator a, b;
    Envelope env;
    Patch patch = patches[0];
};
Voice voices[MAX_VOICES]; // Only the audio thread accesses voices.
// Single producer (GLFW), single consumer (audio callback).
struct Event {
    int key;
    float freq;
    int preset;
    Patch patch;
}; // freq=0: note off
constexpr unsigned CAP = 256;
Event queue[CAP];
std::atomic<unsigned> writePos{0}, readPos{0};
std::atomic<bool> panic{false};
void push(Event e) {
    unsigned w = writePos.load(std::memory_order_relaxed), n = (w + 1) % CAP;
    if (n == readPos.load(std::memory_order_acquire)) {
        panic.store(true);
        return;
    }
    queue[w] = e;
    writePos.store(n, std::memory_order_release);
}
int octave = 0, preset = 0;
bool held[GLFW_KEY_LAST + 1]{};
int mouseNote = -1;
Patch currentPatch = patches[0];
float getBaseFrequency(int key) {
    switch (key) {
    case GLFW_KEY_A:
        return 246.94f; // B3
    case GLFW_KEY_Z:
        return 261.63f; // C4
    case GLFW_KEY_S:
        return 277.18f; // C#4
    case GLFW_KEY_X:
        return 293.66f; // D4
    case GLFW_KEY_D:
        return 311.13f; // D#4
    case GLFW_KEY_C:
        return 329.63f; // E4
    case GLFW_KEY_F:
        return 349.23f; // F4
    case GLFW_KEY_V:
        return 369.99f; // F#4
    case GLFW_KEY_G:
        return 392.00f; // G4
    case GLFW_KEY_B:
        return 415.30f; // G#4
    case GLFW_KEY_H:
        return 440.00f; // A4
    case GLFW_KEY_N:
        return 466.16f; // A#4
    case GLFW_KEY_J:
        return 493.88f; // B4
    case GLFW_KEY_M:
        return 523.25f; // C5
    case GLFW_KEY_K:
        return 554.37f; // C#5
    default:
        return 0.0f;
    }
}

void handle(Event e, float sr) {
    for (auto& v : voices)
        if (v.key == e.key && v.env.stage != Envelope::Idle) {
            if (e.freq == 0)
                v.env.off(v.patch, sr);
            else {
                v.freq = e.freq;
                v.patch = e.patch;
                v.env.on();
            }
            return;
        }
    if (e.freq == 0)
        return;
    Voice* best = &voices[0];
    for (auto& v : voices) {
        if (v.env.stage == Envelope::Idle) {
            best = &v;
            break;
        }
        if (v.env.level < best->env.level)
            best = &v;
    }
    *best = Voice{};
    best->key = e.key;
    best->freq = e.freq;
    best->patch = e.patch;
    best->env.on();
}
void data_callback(ma_device* device, void* output, const void*, ma_uint32 count) {
    float sr = float(device->sampleRate);
    auto* out = static_cast<float*>(output);
    unsigned r = readPos.load(std::memory_order_relaxed);
    unsigned w = writePos.load(std::memory_order_acquire);
    while (r != w) {
        handle(queue[r], sr);
        r = (r + 1) % CAP;
    }
    readPos.store(r, std::memory_order_release);
    if (panic.exchange(false))
        for (auto& v : voices)
            v.env.off(v.patch, sr);
    for (ma_uint32 i = 0; i < count; ++i) {
        float mix = 0;
        for (auto& v : voices) {
            if (v.env.stage == Envelope::Idle)
                continue;
            const auto& p = v.patch;
            float a = v.a.next(p.a, v.freq, sr);
            float b = v.b.next(p.b, v.freq * std::exp2(p.cents / 1200), sr);
            mix += ((1 - p.blend) * a + p.blend * b) * v.env.next(p, sr);
        }
        out[2 * i] = out[2 * i + 1] = std::tanh(mix * .15f);
    }
}
void selectPreset(int index) {
    preset = index;
    currentPatch = patches[index];
}
void noteOn(int key, int id) {
    float f = getBaseFrequency(key);
    if (f > 0)
        push({id, f * std::exp2(float(octave)), preset, currentPatch});
}
void noteOff(int id) { push({id, 0, preset, currentPatch}); }
void key_callback(GLFWwindow* window, int key, int, int action, int) {
    if (action == GLFW_PRESS) {
        if (key == GLFW_KEY_ESCAPE) {
            glfwSetWindowShouldClose(window, true);
            return;
        }
        if (key >= GLFW_KEY_1 && key <= GLFW_KEY_4) {
            selectPreset(key - GLFW_KEY_1);
            return;
        }
        if (key == GLFW_KEY_UP) {
            octave = std::min(2, octave + 1);
            return;
        }
        if (key == GLFW_KEY_DOWN) {
            octave = std::max(-2, octave - 1);
            return;
        }
        if (getBaseFrequency(key) > 0) {
            held[key] = true;
            noteOn(key, key);
        }
    } else if (action == GLFW_RELEASE && getBaseFrequency(key) > 0) {
        held[key] = false;
        noteOff(key);
    }
}
struct PianoKey {
    int key;
    const char* note;
    const char* label;
    float x;
    bool black;
};
constexpr PianoKey piano[] = {
    {GLFW_KEY_A, "B", "A", 0, false},    {GLFW_KEY_Z, "C", "Z", 1, false},
    {GLFW_KEY_X, "D", "X", 2, false},    {GLFW_KEY_C, "E", "C", 3, false},
    {GLFW_KEY_F, "F", "F", 4, false},    {GLFW_KEY_G, "G", "G", 5, false},
    {GLFW_KEY_H, "A", "H", 6, false},    {GLFW_KEY_J, "B", "J", 7, false},
    {GLFW_KEY_M, "C", "M", 8, false},    {GLFW_KEY_S, "C#", "S", 1.7f, true},
    {GLFW_KEY_D, "D#", "D", 2.7f, true}, {GLFW_KEY_V, "F#", "V", 4.7f, true},
    {GLFW_KEY_B, "G#", "B", 5.7f, true}, {GLFW_KEY_N, "A#", "N", 6.7f, true},
    {GLFW_KEY_K, "C#", "K", 8.7f, true}};
// Preserve the original stream key-to-frequency mapping.
void drawPiano() {
    ImVec2 origin = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x, w = width / 9.4f, h = 190;
    ImGui::InvisibleButton("##piano", ImVec2(width, h));
    auto* dl = ImGui::GetWindowDrawList();
    ImVec2 m = ImGui::GetIO().MousePos;
    int hit = -1;
    for (const auto& k : piano) {
        float x = origin.x + k.x * w, kw = k.black ? w * .6f : w - 2, kh = k.black ? h * .62f : h;
        if (m.x >= x && m.x < x + kw && m.y >= origin.y && m.y < origin.y + kh)
            hit = k.key;
    }
    int next = (ImGui::IsItemActive() && ImGui::IsMouseDown(0)) ? hit : -1;
    if (next != mouseNote) {
        if (mouseNote >= 0)
            noteOff(mouseNote + 1000);
        mouseNote = next;
        if (mouseNote >= 0)
            noteOn(mouseNote, mouseNote + 1000);
    }
    for (const auto& k : piano) {
        float x = origin.x + k.x * w, kw = k.black ? w * .6f : w - 2, kh = k.black ? h * .62f : h;
        bool down = held[k.key] || mouseNote == k.key;
        ImU32 color = down      ? IM_COL32(60, 190, 180, 255)
                      : k.black ? IM_COL32(27, 34, 47, 255)
                                : IM_COL32(235, 240, 245, 255);
        dl->AddRectFilled(ImVec2(x, origin.y), ImVec2(x + kw, origin.y + kh), color, 4);
        ImU32 ink = k.black ? IM_COL32_WHITE : IM_COL32(25, 35, 45, 255);
        dl->AddText(ImVec2(x + 5, origin.y + kh - 40), ink, k.note);
        dl->AddText(ImVec2(x + 5, origin.y + kh - 20), ink, k.label);
    }
}
void drawUI() {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("Wave Synth", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextUnformatted("WAVE SYNTH / SVOY DAW");
    const char* names[] = {"1  Sine", "2  Saw Lead", "3  Pluck", "4  Pad"};
    for (int i = 0; i < 4; ++i) {
        if (i)
            ImGui::SameLine();
        if (i == preset)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.08f, .55f, .5f, 1));
        bool selected = i == preset;
        if (ImGui::Button(names[i], ImVec2(115, 36)))
            selectPreset(i);
        if (selected)
            ImGui::PopStyleColor();
    }
    ImGui::Separator();
    const char* waves[] = {"Sine", "Triangle", "Saw", "Square"};
    int a = currentPatch.a, b = currentPatch.b;
    ImGui::SetNextItemWidth(180);
    if (ImGui::Combo("Oscillator A", &a, waves, 4))
        currentPatch.a = Wave(a);
    ImGui::SetNextItemWidth(180);
    if (ImGui::Combo("Oscillator B", &b, waves, 4))
        currentPatch.b = Wave(b);
    ImGui::SliderFloat("Blend", &currentPatch.blend, 0, 1);
    ImGui::SliderFloat("Detune (cents)", &currentPatch.cents, -50, 50);
    ImGui::SliderFloat("Attack (s)", &currentPatch.attack, .001f, 2);
    ImGui::SliderFloat("Decay (s)", &currentPatch.decay, .001f, 2);
    ImGui::SliderFloat("Sustain", &currentPatch.sustain, 0, 1);
    ImGui::SliderFloat("Release (s)", &currentPatch.release, .001f, 3);
    if (ImGui::Button("Octave -"))
        octave = std::max(-2, octave - 1);
    ImGui::SameLine();
    ImGui::Text("%+d", octave);
    ImGui::SameLine();
    if (ImGui::Button("Octave +"))
        octave = std::min(2, octave + 1);
    ImGui::SameLine();
    if (ImGui::Button("Panic")) {
        panic.store(true);
        mouseNote = -1;
        std::fill(std::begin(held), std::end(held), false);
    }
    ImGui::TextDisabled("Settings apply to new notes. Click or play using the labeled keys.");
    drawPiano();
    ImGui::End();
}
int main() {
    if (!glfwInit())
        return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(820, 620, "Wave Synth", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 1;
    }
    auto config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = 48000;
    config.periodSizeInMilliseconds = 10;
    config.dataCallback = data_callback;
    ma_device device;
    if (ma_device_init(nullptr, &config, &device) != MA_SUCCESS) {
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    if (ma_device_start(&device) != MA_SUCCESS) {
        ma_device_uninit(&device);
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    glfwSetKeyCallback(window, key_callback);
    glfwSetWindowFocusCallback(window, [](GLFWwindow*, int focused) {
        if (!focused) {
            panic.store(true);
            mouseNote = -1;
            std::fill(std::begin(held), std::end(held), false);
        }
    });
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui::GetStyle().FrameRounding = 5;
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");
    std::cout << "Notes: A Z S X D C F V G B H N J M K\nPresets: 1 Sine, 2 Saw lead, 3 Pluck, 4 "
                 "Pad\nUp/Down: octave; Esc: exit\n";
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        drawUI();
        ImGui::Render();
        int w, h;
        glfwGetFramebufferSize(window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(.07f, .09f, .13f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    ma_device_uninit(&device);
    glfwDestroyWindow(window);
    glfwTerminate();
}
