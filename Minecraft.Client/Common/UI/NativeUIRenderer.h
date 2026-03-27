#pragma once
#include <cstdint>
#include <vector>
#include <string>

namespace NativeUI
{
    enum : uint32_t
    {
        ALIGN_LEFT      = 0x00u,
        ALIGN_RIGHT     = 0x01u,
        ALIGN_CENTER_X  = 0x02u,
        ALIGN_CENTER_Y  = 0x04u,
        ALIGN_BOTTOM    = 0x08u,
    };

    void BeginFrame();
    void EndFrame();
    void Shutdown();
    bool GetMouseVirtual(float& outX, float& outY);
    void DrawRect(float x, float y, float w, float h, uint32_t color);
    void DrawRectFullscreen(uint32_t color);
    void DrawRoundedRect(float x, float y, float w, float h,
                         float radius, uint32_t color);
    void DrawRoundedBorder(float x, float y, float w, float h,
                           float radius, float thickness, uint32_t color);

    void DrawBorder(float x, float y, float w, float h,
                    float thickness, uint32_t color);

    void DrawLine(float x, float y, float length, float thickness,
                  uint32_t color);

    void DrawLineV(float x, float y, float length, float thickness,
                   uint32_t color);

    void DrawGradientRect(float x, float y, float w, float h,
                          uint32_t topColor, uint32_t bottomColor);

    void DrawGradientRoundedRect(float x, float y, float w, float h,
                                 float radius,
                                 uint32_t topColor, uint32_t bottomColor);

    void DrawDropShadow(float x, float y, float w, float h,
                        float offset = 4.0f, float spread = 6.0f,
                        uint32_t color = 0x60000000u);

    void DrawPanel(float x, float y, float w, float h,
                   float radius = 8.0f,
                   uint32_t bgColor     = 0xF0181818u,
                   uint32_t borderColor = 0xFF333333u,
                   float borderThick    = 1.0f,
                   bool shadow          = true);

    void DrawDivider(float x, float y, float w,
                     uint32_t color = 0xFF333333u,
                     float thickness = 1.0f);

    void DrawText(float x, float y, const wchar_t* text,
                  uint32_t color, float size = 14.0f,
                  uint32_t align = ALIGN_LEFT);

    void DrawShadowText(float x, float y, const wchar_t* text,
                        uint32_t color, float size = 14.0f,
                        uint32_t align = ALIGN_LEFT);

    float DrawTextWrapped(float x, float y, const wchar_t* text,
                          float maxWidth, uint32_t color,
                          float size = 14.0f, uint32_t align = ALIGN_LEFT);

    void MeasureText(const wchar_t* text, float size,
                     float* outWidth, float* outHeight);

    float LineHeight(float size);

    void PushClipRect(float x, float y, float w, float h);
    void PopClipRect();

    void DrawButton(float x, float y, float w, float h,
                    const wchar_t* label, bool focused,
                    bool hovered = false, float labelSize = 16.0f);

    void DrawTextBox(float x, float y, float w, float h,
                     uint32_t tint = 0xFFFFFFFFu);

    void DrawLink(float x, float y, const wchar_t* text,
                  const char* url, bool focused, bool hovered = false,
                  float size = 14.0f, uint32_t align = ALIGN_LEFT,
                  float* outX = nullptr, float* outY = nullptr,
                  float* outW = nullptr, float* outH = nullptr);

    void DrawProgressBar(float x, float y, float w, float h,
                         float progress,
                         uint32_t fillColor  = 0xFF1A71D1u,
                         uint32_t trackColor = 0xFF333333u);

    void DrawSpinner(float cx, float cy, float radius, int tick,
                     uint32_t color = 0xFFFFFFFFu);

    void DrawCheckbox(float x, float y, float size,
                      bool checked, bool focused,
                      bool hovered = false);

    void DrawSlider(float x, float y, float w, float h,
                    float value, bool focused,
                    bool hovered = false,
                    uint32_t fillColor  = 0xFF1A71D1u,
                    uint32_t trackColor = 0xFF333333u);

    void DrawTooltip(float x, float y, const wchar_t* text,
                     float size = 12.0f);

    void OpenURL(const char* url);

    int LoadTexture(const wchar_t* path);

    int LoadTextureByName(int textureName);

    int LoadTextureFromFileDirect(const char* filePath,
                                  int* outWidth = nullptr, int* outHeight = nullptr);

    int LoadTextureFromFile(const char* filePath,
                            int* outWidth = nullptr, int* outHeight = nullptr);

    struct NineSlice
    {
        int tl, tm, tr;
        int ml, mm, mr;
        int bl, bm, br;
        int cornerW, cornerH;
        bool valid;
    };

    NineSlice LoadNineSlice(const char* basePath);

    void DrawNineSlice(float x, float y, float w, float h,
                       const NineSlice& ns, uint32_t tint = 0xFFFFFFFFu);

    struct ThreeSlice
    {
        int left, mid, right;
        int capW, capH;
        bool valid;
    };

    ThreeSlice LoadThreeSlice(const char* basePath);

    void DrawThreeSlice(float x, float y, float w, float h,
                        const ThreeSlice& ts, uint32_t tint = 0xFFFFFFFFu);

    void DrawTexture(float x, float y, float w, float h,
                     int textureId, uint32_t tint = 0xFFFFFFFFu);

    void DrawTextureUV(float x, float y, float w, float h,
                       int textureId,
                       float u0, float v0, float u1, float v1,
                       uint32_t tint = 0xFFFFFFFFu);

    void DrawTextureRounded(float x, float y, float w, float h,
                            int textureId, float radius,
                            uint32_t tint = 0xFFFFFFFFu);

    void DrawTextureFit(float x, float y, float w, float h,
                        int textureId, int texW, int texH,
                        uint32_t tint = 0xFFFFFFFFu);

    class FocusList
    {
    public:
        struct Entry { int id; float x, y, w, h; };

        void Clear() { m_entries.clear(); m_hoveredId = -1; }
        void Add(int id, float x, float y, float w, float h);
        int  GetFocused() const;
        int  GetHovered() const { return m_hoveredId; }
        bool IsFocused(int id) const { return GetFocused() == id; }
        bool IsHovered(int id) const { return m_lastDevice == eDevice_Mouse && m_hoveredId == id; }
        bool IsActive(int id) const { return IsFocused(id) || IsHovered(id); }

        bool ShowFocus(int id) const
        {
            if (m_lastDevice == eDevice_Mouse)
                return m_hoveredId >= 0 && m_hoveredId == id;
            return IsFocused(id);
        }

        void MoveNext();
        void MovePrev();
        void SetFocus(int id);
        bool HitTest(float mx, float my, int& outId) const;
        bool UpdateHover(float mx, float my);
        void ClearHover() { m_hoveredId = -1; }
        int  Count() const { return (int)m_entries.size(); }

        void TickMouse();

        bool IsMouseConsumed() const { return m_mouseConsumed; }

        static constexpr int RESULT_NAVIGATED  = -1;
        static constexpr int RESULT_UNHANDLED  = -2;

        int  HandleMenuKey(int key, int backId = 0,
                           float panelX = 0, float panelY = 0,
                           float panelW = 0, float panelH = 0);

        enum ELastDevice { eDevice_None, eDevice_Gamepad, eDevice_Mouse };
        ELastDevice GetLastDevice() const { return m_lastDevice; }

    private:
        std::vector<Entry> m_entries;
        int  m_focusIdx      = 0;
        int  m_hoveredId      = -1;
        int  m_lastHoveredId  = -1;
        bool m_mouseConsumed  = false;
        ELastDevice m_lastDevice = eDevice_None;
        float m_lastMouseX    = -1.0f;
        float m_lastMouseY    = -1.0f;
    };
}
