#include "ScopeGl.h"

using namespace juce;
using namespace juce::gl;
namespace link = fh::scopelink;

namespace
{
    const char* quadVs = R"(#version 150
out vec2 vUv;
void main()
{
    vec2 p = vec2 ((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    vUv = p * 0.5 + 0.5;
    gl_Position = vec4 (p, 0.0, 1.0);
}
)";

    const char* decayFs = R"(#version 150
uniform vec2 uDecay;
out vec4 frag;
void main() { frag = vec4 (uDecay, 1.0, 1.0); }
)";

    const char* beamVs = R"(#version 150
in vec2 aA;
in vec2 aB;
in vec2 aCorner;
in vec2 aE;
uniform vec2 uRes;
uniform float uSigma;
out float vT;
out float vD;
out float vL;
out vec2 vE;
void main()
{
    vec2 d = aB - aA;
    float L = length (d);
    vec2 dir = L > 1.0e-4 ? d / L : vec2 (1.0, 0.0);
    vec2 nrm = vec2 (-dir.y, dir.x);
    float r = 3.2 * uSigma;
    vec2 p = (aCorner.x < 0.0 ? aA - dir * r : aB + dir * r) + nrm * aCorner.y * r;
    vT = dot (p - aA, dir);
    vD = dot (p - aA, nrm);
    vL = L;
    vE = aE;
    gl_Position = vec4 (p.x / uRes.x * 2.0 - 1.0, 1.0 - p.y / uRes.y * 2.0, 0.0, 1.0);
}
)";

    const char* beamFs = R"(#version 150
in float vT;
in float vD;
in float vL;
in vec2 vE;
uniform float uSigma;
uniform float uNorm;
out vec4 frag;
float erfApprox (float x)
{
    float s = sign (x), a = abs (x);
    float t = 1.0 / (1.0 + 0.3275911 * a);
    float y = 1.0 - (((((1.061405429 * t - 1.453152027) * t) + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t * exp (-a * a);
    return s * y;
}
void main()
{
    float inv = 0.70710678 / uSigma;
    float along = erfApprox ((vL - vT) * inv) + erfApprox (vT * inv);
    float e = exp (-vD * vD / (2.0 * uSigma * uSigma)) * along / (2.0 * max (vL, uSigma)) * uNorm;
    e = clamp (e, 0.0, 1.0e6);
    frag = vec4 (e * vE.x, e * vE.y, 0.0, 0.0);
}
)";

    // Separable gaussians, one direction per pass, two at once: R = narrow glow of the line light L (sigma uSigma),
    // G = wider halo of L^3 (sigma uSigmaWide) - only bright spots (slow beam, crossings) get it. uFromAccum = 1: source
    // is the accumulation buffer, converted to L = min (1, 0.55 tone (slow) + tone (flash)) first (bounded: no sheet).
    const char* blurFs = R"(#version 150
in vec2 vUv;
uniform sampler2D uSrc;
uniform vec2 uStep;
uniform float uSigma;
uniform float uSigmaWide;
uniform float uExposure;
uniform int uFromAccum;
out vec4 frag;
float tone (float v) { v *= uExposure; return v / (1.0 + v); }
vec2 lightAt (vec2 uv)
{
    vec2 a = texture (uSrc, uv).rg;
    if (uFromAccum == 1)
    {
        float l = min (1.0, 0.55 * tone (a.r) + tone (a.g));
        return vec2 (l, l * l * l);
    }
    return a;
}
void main()
{
    int r = int (min (40.0, ceil (3.0 * uSigmaWide)));
    vec2 sum = vec2 (0.0), wsum = vec2 (0.0);
    for (int i = -r; i <= r; ++i)
    {
        float d2 = float (i * i);
        vec2 w = vec2 (exp (-d2 / (2.0 * uSigma * uSigma)), exp (-d2 / (2.0 * uSigmaWide * uSigmaWide)));
        sum += w * lightAt (vUv + uStep * float (i));
        wsum += w;
    }
    frag = vec4 (sum / wsum, 0.0, 1.0);
}
)";

    // Energy limit: min-blend with this constant keeps afterglow from piling up into a bright sheet
    const char* capFs = R"(#version 150
uniform float uCap;
out vec4 frag;
void main() { frag = vec4 (uCap, uCap, uCap, uCap); }
)";

    const char* compositeFs = R"(#version 150
in vec2 vUv;
uniform sampler2D uAccum;
uniform sampler2D uGrat;
uniform vec3 uTrace;
uniform vec3 uGlow;
uniform float uGraticule;
uniform float uTime;
uniform vec2 uRes;
uniform vec3 uBezel;
uniform float uRadius;
uniform float uGlowAmount;
uniform sampler2D uGlowTex;
uniform float uExposure;
uniform float uContrast;
uniform float uWhiteFrom;
uniform float uWhiteAmount;
uniform float uNarrow;
uniform float uWide;
out vec4 frag;
float tone (float v) { v *= uExposure; return v / (1.0 + v); }
void main()
{
    vec2 acc = texture (uAccum, vUv).rg;
    // glow: narrow gaussian of the line light + wider halo around bright spots only, strength uGlowAmount
    vec2 g2 = texture (uGlowTex, vUv).rg;
    float halo = uGlowAmount * (uNarrow * g2.r + uWide * g2.g);
    // soft knee: brightness follows beam dwell time (slow = bright), crossings add up, nothing burns out
    float gl = tone (acc.r);
    float fl = tone (acc.g);
    float L = min (1.0, 0.55 * gl + fl);
    float wt = smoothstep (uWhiteFrom, 1.0, L);
    float u = vUv.x * 2.0 - 1.0;
    float v = 1.0 - vUv.y * 2.0;
    float r2 = u * u * 0.9 + v * v;
    float vignette = 1.0 - 0.55 * smoothstep (0.45, 1.5, r2);
    // glass: faint reflection only - no haze, no grain
    float glass = 0.004 * exp (-((u + 0.45) * (u + 0.45) * 1.6 + (v + 0.55) * (v + 0.55) * 3.0))
                + 0.003 * smoothstep (0.94, 1.0, 1.0 - abs (v + 0.78 - 0.12 * u * u));
    // contrast curve: dim beam edges stay dark (gamma would lift them) -> thin lines
    float core = pow (gl, uContrast), coreF = pow (fl, uContrast);
    float mask = texture (uGrat, vec2 (vUv.x, 1.0 - vUv.y)).a * min (1.0, 2.5 * uGraticule);

    vec3 base = (vec3 (0.0015) + 0.004 * uGlow) * (1.0 - 0.35 * r2);
    // current frame (flash) full, older afterglow dimmed (0.55): you see what is happening now
    vec3 fresh = uGlow + 0.35 * (uTrace - uGlow);
    // phosphor saturation: only the brightest spots bleach towards white
    vec3 light = uGlow * core * 0.55 + fresh * coreF + uGlow * halo + vec3 (uWhiteAmount * wt * wt);
    vec3 col = base + light;
    col = col * (1.0 - 0.30 * mask) + mask * (vec3 (0.015) + vec3 (1.0, 0.60, 0.30) * uGraticule * 0.42);
    col = col * vignette + vec3 (glass);
    col = pow (clamp (col, 0.0, 1.0), vec3 (1.0 / 2.2));

    // rounded tube corners in the bezel colour
    vec2 px = vec2 (vUv.x, 1.0 - vUv.y) * uRes;
    vec2 q = abs (px - uRes * 0.5) - (uRes * 0.5 - vec2 (uRadius));
    float sd = length (max (q, 0.0)) + min (max (q.x, q.y), 0.0) - uRadius;
    float inside = clamp (0.5 - sd, 0.0, 1.0);
    frag = vec4 (mix (uBezel, col, inside), 1.0);
}
)";
}

//==============================================================================================================
struct CrtScreen::Gl
{
    std::unique_ptr<OpenGLShaderProgram> decay, beam, composite, blur, cap;
    GLuint emptyVao = 0, beamVao = 0, beamVbo = 0;
    GLuint fbo = 0, accumTex = 0, gratTex = 0;
    GLuint glowFbo[2] {}, glowTex[2] {};
    int w = 0, h = 0;
    std::vector<float> verts;
    std::vector<link::BeamSample> samples;
    link::BeamSample history[scope::historySize] {};
    int historyCount = 0;
    uint64_t cursor = 0;
    bool primed = false;
    double lastTime = 0.0;

    bool build (OpenGLContext& ctx)
    {
        auto make = [&ctx] (const char* vs, const char* fs) -> std::unique_ptr<OpenGLShaderProgram>
        {
            auto p = std::make_unique<OpenGLShaderProgram> (ctx);
            if (! p->addVertexShader (vs) || ! p->addFragmentShader (fs) || ! p->link())
            {
                DBG (p->getLastError());
                return {};
            }
            return p;
        };
        decay = make (quadVs, decayFs);
        beam = make (beamVs, beamFs);
        composite = make (quadVs, compositeFs);
        blur = make (quadVs, blurFs);
        cap = make (quadVs, capFs);
        if (decay == nullptr || beam == nullptr || composite == nullptr || blur == nullptr || cap == nullptr)
            return false;

        glGenVertexArrays (1, &emptyVao);
        glGenVertexArrays (1, &beamVao);
        glGenBuffers (1, &beamVbo);
        glBindVertexArray (beamVao);
        glBindBuffer (GL_ARRAY_BUFFER, beamVbo);
        const GLsizei stride = 8 * sizeof (float);
        const char* names[] { "aA", "aB", "aCorner", "aE" };
        for (int i = 0; i < 4; ++i)
        {
            const GLint loc = glGetAttribLocation (beam->getProgramID(), names[i]);
            if (loc < 0)
                continue;
            glEnableVertexAttribArray ((GLuint) loc);
            glVertexAttribPointer ((GLuint) loc, 2, GL_FLOAT, GL_FALSE, stride, (const void*) (size_t) (i * 2 * (int) sizeof (float)));
        }
        glBindVertexArray (0);
        glGenFramebuffers (1, &fbo);
        glGenFramebuffers (2, glowFbo);
        return true;
    }

    void resize (int width, int height)
    {
        if (width == w && height == h && accumTex != 0)
            return;
        w = width;
        h = height;
        if (accumTex != 0) glDeleteTextures (1, &accumTex);
        if (gratTex != 0)  glDeleteTextures (1, &gratTex);

        glGenTextures (1, &accumTex);
        glBindTexture (GL_TEXTURE_2D, accumTex);
        glTexImage2D (GL_TEXTURE_2D, 0, GL_RG32F, w, h, 0, GL_RG, GL_FLOAT, nullptr);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glBindFramebuffer (GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, accumTex, 0);
        glClearColor (0, 0, 0, 0);
        glClear (GL_COLOR_BUFFER_BIT);

        // Glow: zwei R16F-Texturen für den getrennten Gauß (waagrecht -> A, senkrecht -> B)
        for (int k = 0; k < 2; ++k)
        {
            if (glowTex[k] != 0) glDeleteTextures (1, &glowTex[k]);
            glGenTextures (1, &glowTex[k]);
            glBindTexture (GL_TEXTURE_2D, glowTex[k]);
            glTexImage2D (GL_TEXTURE_2D, 0, GL_RG16F, w, h, 0, GL_RG, GL_FLOAT, nullptr);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindFramebuffer (GL_FRAMEBUFFER, glowFbo[k]);
            glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, glowTex[k], 0);
            glClear (GL_COLOR_BUFFER_BIT);
        }

        // Raster: Alpha-Maske, Zeile 0 = oben
        const auto mask = scope::makeGraticuleMask (w, h);
        std::vector<uint8> alpha ((size_t) (w * h));
        {
            Image::BitmapData bd (mask, Image::BitmapData::readOnly);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    alpha[(size_t) (y * w + x)] = bd.getPixelColour (x, y).getAlpha();
        }
        glGenTextures (1, &gratTex);
        glBindTexture (GL_TEXTURE_2D, gratTex);
        glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D (GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, alpha.data());
        GLint swizzle[] { GL_ONE, GL_ONE, GL_ONE, GL_RED };
        glTexParameteriv (GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        historyCount = 0;
    }

    void release()
    {
        decay.reset();
        beam.reset();
        composite.reset();
        blur.reset();
        cap.reset();
        for (int k = 0; k < 2; ++k)
        {
            if (glowTex[k] != 0) glDeleteTextures (1, &glowTex[k]);
            if (glowFbo[k] != 0) glDeleteFramebuffers (1, &glowFbo[k]);
            glowTex[k] = glowFbo[k] = 0;
        }
        if (accumTex != 0) glDeleteTextures (1, &accumTex);
        if (gratTex != 0)  glDeleteTextures (1, &gratTex);
        if (fbo != 0)      glDeleteFramebuffers (1, &fbo);
        if (beamVbo != 0)  glDeleteBuffers (1, &beamVbo);
        if (beamVao != 0)  glDeleteVertexArrays (1, &beamVao);
        if (emptyVao != 0) glDeleteVertexArrays (1, &emptyVao);
        accumTex = gratTex = fbo = beamVbo = beamVao = emptyVao = 0;
        w = h = 0;
    }
};

//==============================================================================================================
CrtScreen::CrtScreen (ScopeProcessor& p, bool useOpenGL) : processor (p)
{
    setOpaque (true);
    cpuBeam.resize ((size_t) scope::LocalRing::size);
    if (useOpenGL)
    {
        context.setRenderer (this);
        context.setPreferredVersion (OpenGLContext::Version { 3, 2 });
        context.setComponentPaintingEnabled (false);
        context.setContinuousRepainting (true);
        context.attachTo (*this);
        glActive = true;
        attachedAt = Time::getMillisecondCounterHiRes();
        startTimerHz (4);   // prüft, ob OpenGL wirklich zeichnet
    }
    else
        startTimerHz (30);
}

CrtScreen::~CrtScreen()
{
    stopTimer();
    if (glActive)
        context.detach();
}

void CrtScreen::setBezelColour (Colour c)
{
    bezel.store (c.getARGB());
}

void CrtScreen::resized()
{
    widthPx.store (jmax (1, getWidth()));
    heightPx.store (jmax (1, getHeight()));
}

void CrtScreen::timerCallback()
{
    if (glActive)
    {
        // OpenGL ging nicht (Shader/Treiber) oder hat nach 6 s noch kein Bild gezeichnet (Remote-Desktop ...): Software.
        // Unter Last (viele Builds) braucht das Anlegen des Kontexts manchmal mehrere Sekunden - daher großzügig.
        if (! isShowing())
            attachedAt = Time::getMillisecondCounterHiRes();
        else if (glFailed.load() || (glFrames.load() == 0 && Time::getMillisecondCounterHiRes() - attachedAt > 6000.0))
            switchToSoftware();
        return;
    }
    repaint();
}

void CrtScreen::switchToSoftware()
{
    context.detach();
    glActive = false;
    stopTimer();
    startTimerHz (30);
}

//--- OpenGL ---------------------------------------------------------------------------------------------------
void CrtScreen::newOpenGLContextCreated()
{
    gl = std::make_unique<Gl>();
    if (! gl->build (context))
    {
        gl.reset();
        glFailed.store (true);
    }
}

void CrtScreen::openGLContextClosing()
{
    if (gl != nullptr)
        gl->release();
    gl.reset();
}

void CrtScreen::renderOpenGL()
{
    if (gl == nullptr)
        return;
    auto& G = *gl;

    const double now = Time::getMillisecondCounterHiRes() * 0.001;
    const float dt = G.lastTime > 0.0 ? (float) jlimit (0.0, 0.1, now - G.lastTime) : 1.0f / 60.0f;
    G.lastTime = now;

    const float renderScale = (float) context.getRenderingScale();
    const int W = jmax (1, roundToInt ((float) widthPx.load() * renderScale));
    const int H = jmax (1, roundToInt ((float) heightPx.load() * renderScale));
    G.resize (W, H);

    const auto params = scope::makeDisplayParams (processor.currentLook(), processor.getBeamSampleRate());
    const auto grat = scope::graticuleArea ({ 0.0f, 0.0f, (float) W, (float) H });
    const float k = grat.getWidth() * 0.5f;
    const float cx = grat.getCentreX(), cy = grat.getCentreY();
    const float sigmaPx = jmax (0.45f, params.beamSigma * k);
    const float sigmaX = sigmaPx / k;
    const float eSlow = link::sampleEnergy (params, params.persistence);
    const float eFlash = link::sampleEnergy (params, link::kFlashSeconds);

    // neue Strahlpunkte (beim ersten Bild nur die letzte Zehntelsekunde)
    auto& ring = processor.beamRing();
    if (! G.primed)
    {
        const uint64_t pos = ring.position();
        const uint64_t back = (uint64_t) (params.sampleRate * 0.1f);
        G.cursor = pos > back ? pos - back : 0;
        G.primed = true;
    }
    G.samples.resize ((size_t) scope::LocalRing::size / 2);
    const int n = ring.read (G.cursor, G.samples.data(), (int) G.samples.size());

    const auto& tm = scope::toneMap();
    G.verts.clear();
    auto emit = [&] (float ax, float ay, float bx, float by, float z)
    {
        const float A[2] { cx + ax * k, cy - ay * k * 0.8f }, B[2] { cx + bx * k, cy - by * k * 0.8f };
        const float es = z * eSlow, ef = z * eFlash;
        static const float corners[6][2] { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };
        for (auto& c : corners)
            G.verts.insert (G.verts.end(), { A[0], A[1], B[0], B[1], c[0], c[1], es, ef });
    };
    scope::forEachSegment (G.samples.data(), n, params.smooth != 0, G.history, G.historyCount, emit);

    // 1. Nachleuchten
    glBindFramebuffer (GL_FRAMEBUFFER, G.fbo);
    glViewport (0, 0, W, H);
    glDisable (GL_DEPTH_TEST);
    glDisable (GL_SCISSOR_TEST);
    glEnable (GL_BLEND);
    glBlendFunc (GL_ZERO, GL_SRC_COLOR);
    G.decay->use();
    G.decay->setUniform ("uDecay", std::exp (-dt / jmax (params.persistence, 1.0e-3f)), std::exp (-dt / link::kFlashSeconds));
    glBindVertexArray (G.emptyVao);
    glDrawArrays (GL_TRIANGLES, 0, 3);

    // Energie begrenzen (min-Blend): altes Licht staut sich nicht zu einer Fläche
    glBlendEquation (GL_MIN);
    glBlendFunc (GL_ONE, GL_ONE);
    G.cap->use();
    G.cap->setUniform ("uCap", scope::kMaxLight);
    glDrawArrays (GL_TRIANGLES, 0, 3);
    glBlendEquation (GL_FUNC_ADD);

    // 2. Strahl
    if (! G.verts.empty())
    {
        glBlendFunc (GL_ONE, GL_ONE);
        G.beam->use();
        G.beam->setUniform ("uRes", (float) W, (float) H);
        G.beam->setUniform ("uSigma", sigmaPx);
        G.beam->setUniform ("uNorm", k * (0.004f / sigmaX));
        glBindVertexArray (G.beamVao);
        glBindBuffer (GL_ARRAY_BUFFER, G.beamVbo);
        glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (G.verts.size() * sizeof (float)), G.verts.data(), GL_STREAM_DRAW);
        glDrawArrays (GL_TRIANGLES, 0, (GLsizei) (G.verts.size() / 8));
    }
    glDisable (GL_BLEND);

    // Glow: getrennter Gauß aus dem begrenzten Linienlicht (waagrecht -> A, senkrecht -> B)
    if (params.glow > 0.0f)
    {
        const float sigma = scope::glowSigmaPx (H);
        G.blur->use();
        G.blur->setUniform ("uSigma", sigma);
        G.blur->setUniform ("uSigmaWide", sigma * tm.wideSigma);
        G.blur->setUniform ("uExposure", tm.exposure);
        G.blur->setUniform ("uSrc", 0);
        glActiveTexture (GL_TEXTURE0);
        glBindVertexArray (G.emptyVao);

        glBindFramebuffer (GL_FRAMEBUFFER, G.glowFbo[0]);
        glBindTexture (GL_TEXTURE_2D, G.accumTex);
        G.blur->setUniform ("uFromAccum", 1);
        G.blur->setUniform ("uStep", 1.0f / (float) W, 0.0f);
        glDrawArrays (GL_TRIANGLES, 0, 3);

        glBindFramebuffer (GL_FRAMEBUFFER, G.glowFbo[1]);
        glBindTexture (GL_TEXTURE_2D, G.glowTex[0]);
        G.blur->setUniform ("uFromAccum", 0);
        G.blur->setUniform ("uStep", 0.0f, 1.0f / (float) H);
        glDrawArrays (GL_TRIANGLES, 0, 3);
    }

    // 3. Bild
    glBindFramebuffer (GL_FRAMEBUFFER, context.getFrameBufferID());
    glViewport (0, 0, W, H);
    G.composite->use();
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, G.accumTex);
    G.composite->setUniform ("uAccum", 0);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, G.gratTex);
    G.composite->setUniform ("uGrat", 1);
    glActiveTexture (GL_TEXTURE2);
    glBindTexture (GL_TEXTURE_2D, G.glowTex[1]);
    G.composite->setUniform ("uGlowTex", 2);
    G.composite->setUniform ("uTrace", params.traceRgb[0], params.traceRgb[1], params.traceRgb[2]);
    G.composite->setUniform ("uGlow", params.glowRgb[0], params.glowRgb[1], params.glowRgb[2]);
    G.composite->setUniform ("uGraticule", params.graticule);
    G.composite->setUniform ("uTime", (float) std::fmod (now, 1000.0));
    G.composite->setUniform ("uRes", (float) W, (float) H);
    const auto bz = Colour (bezel.load());
    // Einfassung: sRGB-Farbe linear übergeben (der Shader rechnet die Röhre in linear und wandelt am Ende)
    G.composite->setUniform ("uBezel", bz.getFloatRed(), bz.getFloatGreen(), bz.getFloatBlue());
    G.composite->setUniform ("uRadius", (float) H * 0.055f);
    G.composite->setUniform ("uGlowAmount", params.glow);
    G.composite->setUniform ("uExposure", tm.exposure);
    G.composite->setUniform ("uContrast", tm.contrast);
    G.composite->setUniform ("uWhiteFrom", tm.whiteFrom);
    G.composite->setUniform ("uWhiteAmount", tm.whiteAmount);
    G.composite->setUniform ("uNarrow", tm.narrow);
    G.composite->setUniform ("uWide", tm.wide);
    glBindVertexArray (G.emptyVao);
    glDrawArrays (GL_TRIANGLES, 0, 3);
    glBindVertexArray (0);
    glActiveTexture (GL_TEXTURE0);

    ++glFrames;
}

//--- Software -------------------------------------------------------------------------------------------------
void CrtScreen::paint (Graphics& g)
{
    renderSoftware (g);
}

void CrtScreen::renderSoftware (Graphics& g)
{
    // Editor-Bild (kein Fenster): volle Auflösung; live im Fenster (Rückfall ohne OpenGL): 1x, damit es flüssig bleibt
    const float scale = getPeer() == nullptr ? jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor()) : 1.0f;
    const int W = jmax (1, roundToInt ((float) getWidth() * scale)), H = jmax (1, roundToInt ((float) getHeight() * scale));
    if (cpu.getWidth() != W || cpu.getHeight() != H)
    {
        cpu.setSize (W, H);
        cpuPrimed = false;
    }

    const auto params = scope::makeDisplayParams (processor.currentLook(), processor.getBeamSampleRate());
    auto& ring = processor.beamRing();
    const double now = Time::getMillisecondCounterHiRes() * 0.001;

    if (! cpuPrimed)
    {
        // erstes Bild (auch das Editor-Bild): die letzte gute halbe Sekunde in 60-Hz-Bildern nachspielen
        const uint64_t pos = ring.position();
        const uint64_t back = (uint64_t) jmin ((double) scope::LocalRing::size / 2, (double) params.sampleRate * 0.6);
        cpuCursor = pos > back ? pos - back : 0;
        const int n = ring.read (cpuCursor, cpuBeam.data(), (int) cpuBeam.size());
        const int frame = jmax (1, (int) (params.sampleRate / 60.0f));
        for (int at = 0; at < n; at += frame)
        {
            cpu.decay (1.0f / 60.0f, params);
            cpu.addBeam (cpuBeam.data() + at, jmin (frame, n - at), params);
        }
        cpuPrimed = true;
        lastCpuFrame = now;
    }
    else
    {
        const float dt = (float) jlimit (0.0, 0.1, now - lastCpuFrame);
        lastCpuFrame = now;
        const int n = ring.read (cpuCursor, cpuBeam.data(), (int) cpuBeam.size());
        cpu.decay (dt, params);
        cpu.addBeam (cpuBeam.data(), n, params);
    }

    const auto img = cpu.render (params, noiseSeed++);
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (Colour (bezel.load()));
    g.fillRect (bounds);
    Path clip;
    clip.addRoundedRectangle (bounds, bounds.getHeight() * 0.055f);
    g.saveState();
    g.reduceClipRegion (clip);
    g.drawImage (img, bounds);
    g.restoreState();
}
