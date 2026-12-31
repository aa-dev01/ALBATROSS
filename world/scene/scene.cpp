#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_HDR
#define STBI_ONLY_JPEG
#include <stb_image.h>
#include "scene.hpp"
#include "../acoustics.hpp"
#include "geometry.hpp"
#include "../environment.hpp"
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <string>

namespace albatross {
namespace {
using namespace model;
constexpr float rad = std::numbers::pi_v<float> / 180;
const std::filesystem::path assets = ALBATROSS_ASSETS;
std::string read(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in || in.tellg() <= 0) throw std::runtime_error("Missing scene data " + path.string());
    std::string result(static_cast<size_t>(in.tellg()), '\0');
    in.seekg(0);
    if (!in.read(result.data(), result.size())) throw std::runtime_error("Cannot read " + path.string());
    return result;
}
GLuint build(const std::string& pass, const std::string& source) {
    GLuint program = glCreateProgram();
    char log[2048]{};
    for (GLenum type : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        auto shader = glCreateShader(type);
        std::string code = "#version 330 core\n#define " + pass + "\n" +
                           (type == GL_VERTEX_SHADER ? "#define VERTEX\n" : "") + source;
        auto src = code.c_str();
        glShaderSource(shader, 1, &src, nullptr);
        glCompileShader(shader);
        GLint good;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
        if (!good) {
            glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
            throw std::runtime_error(pass + " shader: " + log);
        }
        glAttachShader(program, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    GLint linked;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        throw std::runtime_error(pass + " link: " + log);
    }
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "clouds"), 0);
    glUniform1i(glGetUniformLocation(program, "photo"), 1);
    glUniform1i(glGetUniformLocation(program, "shade"), 2);
    glUniform1i(glGetUniformLocation(program, "occluders"), 3);
    glUniform1i(glGetUniformLocation(program, "imageTex"), 4);
    glUniform1i(glGetUniformLocation(program, "depthTex"), 5);
    glUniform1i(glGetUniformLocation(program, "volumeTex"), 6);
    return program;
}
void image(GLuint name, const char* file, bool hdr) {
    int w, h, n;
    auto path = (assets / file).string();
    void* data = hdr ? static_cast<void*>(stbi_loadf(path.c_str(), &w, &h, &n, 3))
                     : static_cast<void*>(stbi_load(path.c_str(), &w, &h, &n, 3));
    if (!data) throw std::runtime_error("Cannot load " + path);
    glBindTexture(GL_TEXTURE_2D, name);
    glTexImage2D(GL_TEXTURE_2D, 0, hdr ? GL_RGB16F : GL_RGB8, w, h, 0, GL_RGB,
                 hdr ? GL_FLOAT : GL_UNSIGNED_BYTE, data);
    stbi_image_free(data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, hdr ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
struct Axes {
    V right, forward, up;
    Axes(float yaw, float pitch, float roll) {
        const V base{std::cos(yaw), -std::sin(yaw), 0};
        forward = {std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
        right = base * std::cos(roll) - cross(base, forward) * std::sin(roll);
        up = cross(right, forward);
    }
};
static_assert(sizeof(Axes) == 9 * sizeof(float));
} // namespace

struct Scenery::Gpu {
    const bool showLightning = !std::getenv("ALBATROSS_NO_FLASH");
    GLuint vao[5]{}, buffer[6]{}, textures[5]{}, sky{}, blocks{}, land{}, aircraft{}, shadowPass{}, shadowTarget{};
    GLuint flow{};
    GLuint studio{},plinth{};
    std::vector<V> rigPoints;
    std::vector<Vertex> ribbons;
    GLsizei cityVertices{}, cubVertices{}, ternVertices{}, rigVertices{}, landIndices{};
    GLuint atmosphere{}, weatherTarget{}, weatherTextures[3]{};
    int lastWidth{}, lastHeight{};
    void stormTarget(int w, int h) {
        if (!weatherTarget) {
            glGenFramebuffers(1, &weatherTarget);
            glGenTextures(3, weatherTextures);
            glActiveTexture(GL_TEXTURE6);
            glBindTexture(GL_TEXTURE_3D, weatherTextures[2]);
            std::vector<uint8_t> density(64*64*64);
            uint32_t state = 0x564f4c;
            for (auto& sample : density) {
                state = 1664525u*state + 1013904223u;
                sample = state >> 24;
            }
            glTexImage3D(GL_TEXTURE_3D,0,GL_R8,64,64,64,0,GL_RED,GL_UNSIGNED_BYTE,density.data());
            glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        }
        glBindFramebuffer(GL_FRAMEBUFFER,weatherTarget);
        if (w == lastWidth && h == lastHeight) return;
        for (int i=0;i<2;++i) {
            glActiveTexture(GL_TEXTURE4+i);
            glBindTexture(GL_TEXTURE_2D,weatherTextures[i]);
            glTexImage2D(GL_TEXTURE_2D,0,i ? GL_DEPTH_COMPONENT24 : GL_RGBA8,w,h,0,
                         i ? GL_DEPTH_COMPONENT : GL_RGBA,GL_UNSIGNED_INT,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glFramebufferTexture2D(GL_FRAMEBUFFER,i ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0,
                                   GL_TEXTURE_2D,weatherTextures[i],0);
        }
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Storm framebuffer incomplete");
        lastWidth=w;
        lastHeight=h;
    }
    void landscape(const std::string& data) {
        using namespace berlin;
        // Same southwest-to-northeast grid and diagonal used by ground().
        std::vector<V> points;
        std::vector<GLuint> triangles;
        points.reserve(side*side);
        triangles.reserve((side-1)*(side-1)*6);
        for (int j = 0; j < side; ++j)
            for (int i = 0; i < side; ++i) {
                float x = i*spacing-span, y = j*spacing-span;
                points.push_back({x,y,float(ground(x,y)-datum)});
                if (i+1 == side || j+1 == side) continue;
                GLuint k = j*side+i;
                triangles.insert(triangles.end(), {k,k+1,k+side, k+side,k+1,k+side+1});
            }
        auto upload = [&](int slot) {
            glBindVertexArray(vao[slot]);
            glBindBuffer(GL_ARRAY_BUFFER, buffer[slot]);
            glBufferData(GL_ARRAY_BUFFER, points.size()*sizeof(V), points.data(), GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(V), nullptr);
        };
        upload(2);
        landIndices = triangles.size();
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer[4]);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, triangles.size()*sizeof(GLuint), triangles.data(), GL_STATIC_DRAW);
        points.clear();
        for (size_t i = 0; i < data.size(); i += 6) {
            int16_t v[3];
            std::memcpy(v, data.data()+i, 6);
            points.push_back({float(v[0]), float(v[1]), float(v[2]+8*(ground(v[0]/8.,v[1]/8.)-datum))});
        }
        upload(3);
    }
    void init() {
        const auto source = read(ALBATROSS_SHADER);
        sky = build("BACKGROUND", source);
        atmosphere = build("VOLUME", source);
        flow = build("FLOW", source);
        blocks = build("CITY", source);
        land = build("LAND", source);
        aircraft = build("AIRCRAFT", source);
        studio = build("AIRCRAFT\n#define STUDIO", source);
        plinth = build("BACKGROUND\n#define STUDIO", source);
        shadowPass = build("AIRFRAME_SHADOW", source);
        auto shadow = build("SHADOW", source);
        glGenTextures(5, textures);
        glActiveTexture(GL_TEXTURE0);
        image(textures[0], "evening_road_01_puresky_4k.hdr", true);
        image(textures[1], "tempelhof.jpg", false);
        auto data = read(assets / "berlin.mesh");
        if (data.size() % 18) throw std::runtime_error("Incomplete Berlin mesh");
        cityVertices = data.size() / 6;
        glGenVertexArrays(5, vao);
        glGenBuffers(6, buffer);
        glBindVertexArray(vao[4]);
        glBindBuffer(GL_ARRAY_BUFFER,buffer[5]);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1,1,GL_FLOAT,GL_FALSE,sizeof(Vertex),
                              reinterpret_cast<void*>(offsetof(Vertex,material)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2,1,GL_FLOAT,GL_FALSE,sizeof(Vertex),
                              reinterpret_cast<void*>(offsetof(Vertex,hinge)));
        landscape(data);
        glBindVertexArray(vao[0]);
        glBindBuffer(GL_ARRAY_BUFFER, buffer[0]);
        glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_SHORT, GL_FALSE, 0, nullptr);

        // Static city shadow map in the light's oblique projection.
        GLuint fbo{};
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        for (int slot : {2,4}) {
            glBindVertexArray(vao[slot == 2 ? 0 : 3]);
            glBindTexture(GL_TEXTURE_2D, textures[slot]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 4096, 4096, 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                         nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, textures[slot], 0);
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
                throw std::runtime_error("Incomplete city shadow map");
            glEnable(GL_DEPTH_TEST);
            glClear(GL_DEPTH_BUFFER_BIT);
            glViewport(0, 0, 4096, 4096);
            glDrawArrays(GL_TRIANGLES, 0, cityVertices);
        }
        glBindTexture(GL_TEXTURE_2D, textures[3]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 1024, 1024, 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                     nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, textures[3], 0);
        shadowTarget = fbo;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteProgram(shadow);
        glDisable(GL_DEPTH_TEST);
        auto plane = buildCub();
        cubVertices = plane.size();
        auto probe=buildProbe();
        plane.insert(plane.end(),probe.begin(),probe.end());
        rigVertices=plane.size();
        rigPoints.reserve(plane.size());
        for (const auto& vertex:plane) rigPoints.push_back(vertex.pos);
        auto tern = buildTern();
        ternVertices=tern.size();
        plane.insert(plane.end(),tern.begin(),tern.end());
        glBindVertexArray(vao[1]);
        glBindBuffer(GL_ARRAY_BUFFER, buffer[1]);
        glBufferData(GL_ARRAY_BUFFER, sizeof(Vertex) * plane.size(), plane.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                              reinterpret_cast<void*>(offsetof(Vertex, material)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                              reinterpret_cast<void*>(offsetof(Vertex, hinge)));
        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glUseProgram(0);
    }
    ~Gpu() {
        glDeleteTextures(3,weatherTextures);
        glDeleteFramebuffers(1,&weatherTarget);
        glDeleteProgram(atmosphere);
        glDeleteProgram(flow);
        glDeleteBuffers(6, buffer);
        glDeleteVertexArrays(5, vao);
        glDeleteFramebuffers(1, &shadowTarget);
        glDeleteTextures(5, textures);
        for (auto program : {sky, blocks, land, aircraft, shadowPass,studio,plinth})
            glDeleteProgram(program);
    }
};
Scenery::Scenery() : gpu(std::make_unique<Gpu>()) {
    gpu->init();
}
Scenery::~Scenery() = default;
unsigned Scenery::aerial() const {
    return gpu->textures[1];
}
Projection::Point Scenery::bench(const View& view,Controls surfaces,std::array<float,3> anchor,
                                 int x,int y,int width,int height) const {
    Axes camera(view.azimuth*rad,-view.elevation*rad,0);
    auto dot=[](V a,V b){ return a.x*b.x+a.y*b.y+a.z*b.z; };
    float fy=2.85f,fx=fy*height/width;
    // Fit the unarticulated rig between the header and telemetry strip.
    // A wing pointing at the camera can be much closer than the fuselage.
    const V centre{0,-.8f,-.41f};
    float fit=10.4f;
    for (V p:gpu->rigPoints) {
        V v=p-centre;
        float u=fx*std::abs(dot(v,camera.right)),h=fy*dot(v,camera.up);
        float extent=std::max(u/.95f,h>0?h/.84f:-h/.53f);
        fit=std::max(fit,extent-dot(v,camera.forward));
    }
    V eye=centre-camera.forward*(view.distance*fit);
    const V matrix[]{camera.right,camera.up,camera.forward};
    glViewport(x,y,width,height);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,gpu->textures[0]);
    for (auto program:{gpu->plinth,gpu->studio}) {
        glUseProgram(program);
        auto loc=[program](const char* name){return glGetUniformLocation(program,name);};
        glUniform2f(loc("lens"),fx,fy);
        glUniform3f(loc("eye"),eye.x,eye.y,eye.z);
        glUniformMatrix3fv(loc("camera"),1,GL_FALSE,&matrix[0].x);
        if (program==gpu->plinth) {
            glBindVertexArray(gpu->vao[0]);
            glDrawArrays(GL_TRIANGLES,0,3);
        } else {
            glEnable(GL_DEPTH_TEST);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
            const Axes body(0,0,0);
            glUniformMatrix3fv(loc("body"),1,GL_FALSE,&body.right.x);
            glUniform1f(loc("nearPlane"),.1f);
            glUniform3f(loc("applied"),surfaces.pitch,surfaces.roll,surfaces.yaw);
            glUniform3f(loc("paintColor"),.96f,.53f,.065f);
            glBindVertexArray(gpu->vao[1]);
            glDrawArrays(GL_TRIANGLES,0,gpu->rigVertices);
        }
    }
    glBindVertexArray(0);
    glUseProgram(0);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    V d=V{anchor[0],anchor[1],anchor[2]}-eye;
    return {.5f+.5f*fx*dot(d,camera.right)/dot(d,camera.forward),
            .555f-.5f*fy*dot(d,camera.up)/dot(d,camera.forward)};
}
void Scenery::flyby(const Frame& f, const Frame* original, const View& view, int x, int y, int width,
                    int height, Projection* forces, std::span<Exposure> group) const {
    auto& t = f.truth;
    auto place = [](const Truth& state) -> V {
        return {float(berlin::east(state)), float(berlin::north(state)), float(state.altitude_m-berlin::datum)};
    };
    V pos = place(t);
    Axes body(t.heading_rad, t.pitch_rad, t.roll_rad);
    Axes camera(t.heading_rad + view.azimuth * rad, -view.elevation * rad,
                group.empty() ? .10f * std::sin(t.roll_rad) : 0.f);
    float aspect = float(width) / height;
    float fy = std::clamp(aspect * .97f, 1.72f, 2.16f), fx = fy / aspect;
    const bool tern = f.power.tern;
    const auto first=tern?gpu->rigVertices:0;
    const auto vertices=tern?gpu->ternVertices:gpu->cubVertices;
    V centre = pos - body.forward * (tern?.18f:.72f);
    // Keep sufficient distance even in an ultrawide view.
    V eye = centre - camera.forward * (view.distance * (tern?3.05f:12.7f) * std::max(fx, .80f));
    auto dot=[](V a,V b) { return a.x*b.x+a.y*b.y+a.z*b.z; };
    if (!group.empty()) {
        // Fit a perspective frustum around the real positions. Apply zoom
        // only after fitting. Never push individual aircraft apart.
        V low{},high{};
        for (auto& m:group) if (m.frame) {
            V d=place(m.frame->truth)-pos;
            V q{dot(d,camera.right),dot(d,camera.up),dot(d,camera.forward)};
            low={std::min(low.x,q.x),std::min(low.y,q.y),std::min(low.z,q.z)};
            high={std::max(high.x,q.x),std::max(high.y,q.y),std::max(high.z,q.z)};
        }
        V mid=(low+high)*.5f;
        centre=pos+camera.right*mid.x+camera.up*mid.y+camera.forward*mid.z;
        float distance=0;
        for (auto& m:group) if (m.frame) {
            V d=place(m.frame->truth)-centre;
            distance=std::max(distance,std::max(
                (std::abs(dot(d,camera.right))+6)*fx/.88f,
                (std::abs(dot(d,camera.up))+5)*fy/.64f)-dot(d,camera.forward)+4.f);
        }
        eye=centre-camera.forward*(distance*view.distance);
    }
    const float floor = f.terrain ? berlin::surface(eye.x,eye.y)-berlin::datum : 0.;
    eye.z = std::max(eye.z, floor+.5f);
    if (view.station) {
        const auto& s=*view.station;
        eye={float(s.east),float(s.north),float(s.altitude-berlin::datum)};
        V d=centre-eye;
        camera=Axes(std::atan2(d.x,d.y),std::atan2(d.z,std::hypot(d.x,d.y)),0);
        fy=std::max(1.7f,std::sqrt(dot(d,d))/(7.f*view.distance));
        fx=fy/aspect;
    }
    const V cameraMatrix[]{camera.right,camera.up,camera.forward};
    for (auto& m:group) if (m.frame) {
        V d=place(m.frame->truth)-eye;
        m.depth=dot(d,camera.forward);
        if (m.depth>.1f)
            m.point={.5f+.5f*fx*dot(d,camera.right)/m.depth,
                     .555f-.5f*fy*dot(d,camera.up)/m.depth};
    }
    if (forces) {
        // Same perspective and lens shift as scene.glsl. Anchor at the body
        // reference point. Compress the length to keep small side loads visible.
        auto project = [&](V point) {
            V d = point-eye;
            auto dot = [d](V a) { return d.x*a.x + d.y*a.y + d.z*a.z; };
            const float scale = .5f / dot(camera.forward);
            return Projection::Point{.5f + fx*scale*dot(camera.right),
                                     .555f - fy*scale*dot(camera.up)};
        };
        forces->origin = project(pos);
        size_t i = 0;
        for (auto v : {f.aero.lift, f.aero.drag, f.aero.side}) {
            V axis = body.forward*float(v.forward) + body.right*float(v.right) - body.up*float(v.down);
            const float length = std::clamp(std::asinh(v.newtons/120.)*1.04, -4.8, 4.8);
            forces->tips[i++] = project(pos + axis*length);
        }
    }
    auto animate = [](GLuint program, const Frame& frame) {
        glUniform2f(glGetUniformLocation(program, "ailerons"),frame.left,frame.right);
        const auto& a = frame.applied;
        glUniform3f(glGetUniformLocation(program, "applied"), a.pitch, a.roll, a.yaw);
    };
    glBindFramebuffer(GL_FRAMEBUFFER, gpu->shadowTarget);
    glViewport(0, 0, 1024, 1024);
    glEnable(GL_DEPTH_TEST);
    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(gpu->shadowPass);
    animate(gpu->shadowPass, f);
    glUniformMatrix3fv(glGetUniformLocation(gpu->shadowPass, "body"), 1, GL_FALSE, &body.right.x);
    glBindVertexArray(gpu->vao[1]);
    glDrawArrays(GL_TRIANGLES, first, vertices);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (f.cell.active) {
        gpu->stormTarget(width,height);
        glViewport(0,0,width,height);
        glClear(GL_DEPTH_BUFFER_BIT);
    } else glViewport(x, y, width, height);
    auto use = [&](GLuint program) {
        glUseProgram(program);
        auto loc = [&](const char* name) { return glGetUniformLocation(program, name); };
        glUniform2f(loc("lens"), fx, fy);
        glUniform1f(loc("nearPlane"),view.station?1.5f:.09f);
        glUniform3f(loc("centre"), pos.x, pos.y, pos.z);
        glUniform3f(loc("eye"), eye.x, eye.y, eye.z);
        glUniformMatrix3fv(loc("camera"), 1, GL_FALSE, &cameraMatrix[0].x);
        glUniformMatrix3fv(loc("body"), 1, GL_FALSE, &body.right.x);
    };
    for (int i = 3; i >= 0; --i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, gpu->textures[i == 2 && f.terrain ? 4 : i]);
    }
    glBindVertexArray(gpu->vao[0]);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    use(gpu->sky);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEnable(GL_DEPTH_TEST);
    if (f.terrain) {
        use(gpu->land);
        glBindVertexArray(gpu->vao[2]);
        glDrawElements(GL_TRIANGLES, gpu->landIndices, GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(gpu->vao[f.terrain ? 3 : 0]);
    use(gpu->blocks);
    glDrawArrays(GL_TRIANGLES, 0, gpu->cityVertices);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    use(gpu->aircraft);
    animate(gpu->aircraft, f);
    glBindVertexArray(gpu->vao[1]);
    GLint tint = glGetUniformLocation(gpu->aircraft, "original");
    GLint paint = glGetUniformLocation(gpu->aircraft, "paintColor");
    if (group.size()==1) glUniform3fv(paint,1,group.front().tint.data());
    else glUniform3f(paint,0,0,0);
    glUniform1f(tint, 0);
    glDrawArrays(GL_TRIANGLES, first, vertices);
    for (const auto& m:group) {
        if (!m.frame || m.frame==&f) continue;
        const auto& ref=m.frame->truth;
        V past=place(ref);
        const auto delta=past-pos;
        if (dot(delta,delta)<.0001f) continue;
        Axes pose(ref.heading_rad,ref.pitch_rad,ref.roll_rad);
        animate(gpu->aircraft,*m.frame);
        glUniformMatrix3fv(glGetUniformLocation(gpu->aircraft,"body"),1,GL_FALSE,&pose.right.x);
        glUniform3f(glGetUniformLocation(gpu->aircraft,"centre"),past.x,past.y,past.z);
        glUniform3fv(paint,1,m.tint.data());
        glDrawArrays(GL_TRIANGLES,first,vertices);
    }
    if (original) {
        const auto& ref = original->truth;
        const auto past = place(ref);
        const auto delta = past - pos;
        const float distance = std::hypot(delta.x, delta.y, delta.z);
        if (distance > .25f) {
            Axes reference(ref.heading_rad, ref.pitch_rad, ref.roll_rad);
            animate(gpu->aircraft, *original);
            glUniformMatrix3fv(glGetUniformLocation(gpu->aircraft, "body"), 1, GL_FALSE, &reference.right.x);
            glUniform3f(glGetUniformLocation(gpu->aircraft, "centre"), past.x, past.y, past.z);
            glUniform1f(tint, std::min(1.f, (distance - .25f) * .7f));
            glDrawArrays(GL_TRIANGLES, first, vertices);
        }
    }
    if (!group.empty()) {
        use(gpu->flow);
        glBindVertexArray(gpu->vao[4]);
        glBindBuffer(GL_ARRAY_BUFFER,gpu->buffer[5]);
        glDepthMask(GL_FALSE);
        for (const auto& m:group) {
            auto& lines=gpu->ribbons;
            lines.clear();
            if (m.trail.size()<2) continue;
            auto pair=[&](size_t i) {
                V p=place(*m.trail[i]);
                V d=place(*m.trail[std::min(i+1,m.trail.size()-1)])-place(*m.trail[i?i-1:0]);
                V side=cross(d,eye-p);
                float halfWidth=std::max(.08f,dot(p-eye,camera.forward)/(height*fy))*(m.selected?3.6f:1.55f);
                side=side*(halfWidth/std::sqrt(std::max(.000001f,dot(side,side))));
                float alpha=(m.selected?.96f:.64f)*float(i)/(m.trail.size()-1);
                lines.push_back({p-side,0,alpha});
                lines.push_back({p+side,0,alpha});
            };
            for (size_t i=0;i<m.trail.size();++i) pair(i);
            glUniform3fv(glGetUniformLocation(gpu->flow,"paintColor"),1,m.tint.data());
            glBufferData(GL_ARRAY_BUFFER,lines.size()*sizeof(Vertex),lines.data(),GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLE_STRIP,0,lines.size());
        }
        glUniform3f(glGetUniformLocation(gpu->flow,"paintColor"),0,0,0);
        glDepthMask(GL_TRUE);
        glBindBuffer(GL_ARRAY_BUFFER,0);
    }
    if (view.flow && (f.airspace.mask & spatial)) {
        auto& lines=gpu->ribbons;
        flowLines(lines,f.airspace,eye,camera.forward,view.distance);
        use(gpu->flow);
        glBindVertexArray(gpu->vao[4]);
        glBindBuffer(GL_ARRAY_BUFFER,gpu->buffer[5]);
        glBufferData(GL_ARRAY_BUFFER,lines.size()*sizeof(Vertex),lines.data(),GL_STREAM_DRAW);
        glDepthMask(GL_FALSE);
        glDrawArrays(GL_TRIANGLES,0,lines.size());
        glDepthMask(GL_TRUE);
        glBindBuffer(GL_ARRAY_BUFFER,0);
    }
    if (f.cell.active) {
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glViewport(x,y,width,height);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        const auto pass = gpu->atmosphere;
        use(pass);
        const auto rain=view.station?stormAt(eye.x,eye.y,eye.z+berlin::datum,
            f.airspace.time,f.airspace.seed).rain:f.cell.rain;
        glUniform4f(glGetUniformLocation(pass,"cell"),f.cell.east,f.cell.north,rain,
                    gpu->showLightning && !view.station ? f.cell.flash : 0.);
        glUniform1f(glGetUniformLocation(pass,"seconds"),(f.tick-1)*dt);
        for (int i=2;i>=0;--i) {
            glActiveTexture(GL_TEXTURE4+i);
            glBindTexture(i==2 ? GL_TEXTURE_3D : GL_TEXTURE_2D,gpu->weatherTextures[i]);
        }
        glDrawArrays(GL_TRIANGLES,0,3);
        glActiveTexture(GL_TEXTURE0);
    }
    glBindVertexArray(0);
    glUseProgram(0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
}
} // namespace albatross
