#pragma once

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ImDrawData;

namespace Fluggegecheimen::UI
{
    class Dx11ImGuiBackend
    {
    public:
        static bool Init(ID3D11Device* device, ID3D11DeviceContext* context);
        static void Shutdown();
        static void NewFrame();
        static void RenderDrawData(ImDrawData* drawData);
    };
}
