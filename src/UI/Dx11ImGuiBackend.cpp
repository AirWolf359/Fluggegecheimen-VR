#include "UI/Dx11ImGuiBackend.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <imgui.h>

namespace Fluggegecheimen::UI
{
    namespace
    {
        struct VertexConstantBuffer
        {
            float mvp[4][4];
        };

        struct TextureResource
        {
            ID3D11Texture2D*          texture{ nullptr };
            ID3D11ShaderResourceView* srv{ nullptr };
        };

        struct BackendState
        {
            ID3D11Device*            device{ nullptr };
            ID3D11DeviceContext*     context{ nullptr };
            ID3D11Buffer*            vb{ nullptr };
            ID3D11Buffer*            ib{ nullptr };
            ID3D11VertexShader*      vs{ nullptr };
            ID3D11InputLayout*       inputLayout{ nullptr };
            ID3D11Buffer*            cb{ nullptr };
            ID3D11PixelShader*       ps{ nullptr };
            ID3D11SamplerState*      samplerLinear{ nullptr };
            ID3D11RasterizerState*   rasterizerState{ nullptr };
            ID3D11BlendState*        blendState{ nullptr };
            ID3D11DepthStencilState* depthStencilState{ nullptr };

            int vbCapacity{ 0 };
            int ibCapacity{ 0 };
            int vbCursor{ 0 };
            int ibCursor{ 0 };

            bool   cbValid{ false };
            ImVec2 cbDispPos{ 0.0f, 0.0f };
            ImVec2 cbDispSize{ 0.0f, 0.0f };
        };

        constexpr int kInitialVbVertices = 8192;
        constexpr int kInitialIbIndices = 16384;

        BackendState* GetBackend() noexcept
        {
            return ImGui::GetCurrentContext()
                       ? static_cast<BackendState*>(ImGui::GetIO().BackendRendererUserData)
                       : nullptr;
        }

        void DestroyTexture(ImTextureData* a_tex)
        {
            if (!a_tex) {
                return;
            }
            if (auto* bt = static_cast<TextureResource*>(a_tex->BackendUserData)) {
                if (bt->srv) {
                    bt->srv->Release();
                }
                if (bt->texture) {
                    bt->texture->Release();
                }
                delete bt;
                a_tex->SetTexID(ImTextureID_Invalid);
                a_tex->BackendUserData = nullptr;
            }
            a_tex->SetStatus(ImTextureStatus_Destroyed);
        }

        void UpdateTexture(BackendState* a_bd, ImTextureData* a_tex)
        {
            if (!a_bd || !a_tex) {
                return;
            }
            if (a_tex->Status == ImTextureStatus_WantCreate) {
                auto* bt = new TextureResource();
                D3D11_TEXTURE2D_DESC desc{};
                desc.Width = static_cast<UINT>(a_tex->Width);
                desc.Height = static_cast<UINT>(a_tex->Height);
                desc.MipLevels = 1;
                desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_DEFAULT;
                desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

                D3D11_SUBRESOURCE_DATA subResource{};
                subResource.pSysMem = a_tex->GetPixels();
                subResource.SysMemPitch = desc.Width * 4;
                if (FAILED(a_bd->device->CreateTexture2D(&desc, &subResource, &bt->texture)) || !bt->texture) {
                    delete bt;
                    return;
                }

                D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
                srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                srvDesc.Texture2D.MipLevels = desc.MipLevels;
                if (FAILED(a_bd->device->CreateShaderResourceView(bt->texture, &srvDesc, &bt->srv)) || !bt->srv) {
                    bt->texture->Release();
                    delete bt;
                    return;
                }

                a_tex->SetTexID(reinterpret_cast<ImTextureID>(bt->srv));
                a_tex->SetStatus(ImTextureStatus_OK);
                a_tex->BackendUserData = bt;
            } else if (a_tex->Status == ImTextureStatus_WantUpdates) {
                if (auto* bt = static_cast<TextureResource*>(a_tex->BackendUserData); bt && bt->texture) {
                    for (const ImTextureRect& r : a_tex->Updates) {
                        const D3D11_BOX box = {
                            static_cast<UINT>(r.x),
                            static_cast<UINT>(r.y),
                            0u,
                            static_cast<UINT>(r.x + r.w),
                            static_cast<UINT>(r.y + r.h),
                            1u
                        };
                        a_bd->context->UpdateSubresource(
                            bt->texture,
                            0,
                            &box,
                            a_tex->GetPixelsAt(r.x, r.y),
                            static_cast<UINT>(a_tex->GetPitch()),
                            0);
                    }
                    a_tex->SetStatus(ImTextureStatus_OK);
                }
            }
            if (a_tex->Status == ImTextureStatus_WantDestroy && a_tex->UnusedFrames > 0) {
                DestroyTexture(a_tex);
            }
        }

        bool CreateDynamicBuffer(ID3D11Device* a_dev, UINT a_byteWidth, UINT a_bindFlags, ID3D11Buffer** a_out)
        {
            D3D11_BUFFER_DESC desc{};
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.ByteWidth = a_byteWidth;
            desc.BindFlags = a_bindFlags;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            return SUCCEEDED(a_dev->CreateBuffer(&desc, nullptr, a_out)) && (*a_out != nullptr);
        }

        void InvalidateDeviceObjects(BackendState* a_bd)
        {
            if (!a_bd) {
                return;
            }
            if (ImGui::GetCurrentContext()) {
                for (ImTextureData* tex : ImGui::GetPlatformIO().Textures) {
                    if (tex && tex->RefCount == 1) {
                        DestroyTexture(tex);
                    }
                }
            }
            auto safeRel = [](auto*& a_p) {
                if (a_p) {
                    a_p->Release();
                    a_p = nullptr;
                }
            };
            safeRel(a_bd->samplerLinear);
            safeRel(a_bd->ib);
            safeRel(a_bd->vb);
            safeRel(a_bd->blendState);
            safeRel(a_bd->depthStencilState);
            safeRel(a_bd->rasterizerState);
            safeRel(a_bd->ps);
            safeRel(a_bd->cb);
            safeRel(a_bd->inputLayout);
            safeRel(a_bd->vs);
            a_bd->vbCapacity = 0;
            a_bd->ibCapacity = 0;
            a_bd->vbCursor = 0;
            a_bd->ibCursor = 0;
            a_bd->cbValid = false;
        }

        bool CreateDeviceObjects(BackendState* a_bd)
        {
            if (!a_bd || !a_bd->device) {
                return false;
            }
            InvalidateDeviceObjects(a_bd);

            {
                static constexpr const char* kVsSrc = R"(
cbuffer vertexBuffer : register(b0)
{
    float4x4 ProjectionMatrix;
};
struct VS_INPUT
{
    float2 pos : POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
};
struct PS_INPUT
{
    float4 pos : SV_POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
};
PS_INPUT main(VS_INPUT input)
{
    PS_INPUT output;
    output.pos = mul(ProjectionMatrix, float4(input.pos.xy, 0.0f, 1.0f));
    output.col = input.col;
    output.uv  = input.uv;
    return output;
})";
                ID3DBlob* vsBlob = nullptr;
                if (FAILED(::D3DCompile(kVsSrc, std::strlen(kVsSrc), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &vsBlob, nullptr))) {
                    return false;
                }
                if (FAILED(a_bd->device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &a_bd->vs))) {
                    vsBlob->Release();
                    return false;
                }
                D3D11_INPUT_ELEMENT_DESC layout[] = {
                    { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(ImDrawVert, pos)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
                    { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(ImDrawVert, uv)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
                    { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, static_cast<UINT>(offsetof(ImDrawVert, col)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
                };
                const HRESULT ilHr = a_bd->device->CreateInputLayout(
                    layout, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &a_bd->inputLayout);
                vsBlob->Release();
                if (FAILED(ilHr)) {
                    return false;
                }
                if (!CreateDynamicBuffer(a_bd->device, sizeof(VertexConstantBuffer), D3D11_BIND_CONSTANT_BUFFER, &a_bd->cb)) {
                    return false;
                }
            }

            {
                static constexpr const char* kPsSrc = R"(
struct PS_INPUT
{
    float4 pos : SV_POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
};
sampler sampler0;
Texture2D texture0;
float4 main(PS_INPUT input) : SV_Target
{
    return input.col * texture0.Sample(sampler0, input.uv);
})";
                ID3DBlob* psBlob = nullptr;
                if (FAILED(::D3DCompile(kPsSrc, std::strlen(kPsSrc), nullptr, nullptr, nullptr, "main", "ps_4_0", 0, 0, &psBlob, nullptr))) {
                    return false;
                }
                const HRESULT psHr = a_bd->device->CreatePixelShader(
                    psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &a_bd->ps);
                psBlob->Release();
                if (FAILED(psHr)) {
                    return false;
                }
            }

            {
                D3D11_BLEND_DESC desc{};
                desc.RenderTarget[0].BlendEnable = TRUE;
                desc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
                desc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
                desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
                desc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
                desc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
                desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
                desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
                if (FAILED(a_bd->device->CreateBlendState(&desc, &a_bd->blendState))) {
                    return false;
                }
            }

            {
                D3D11_RASTERIZER_DESC desc{};
                desc.FillMode = D3D11_FILL_SOLID;
                desc.CullMode = D3D11_CULL_NONE;
                desc.ScissorEnable = TRUE;
                desc.DepthClipEnable = TRUE;
                if (FAILED(a_bd->device->CreateRasterizerState(&desc, &a_bd->rasterizerState))) {
                    return false;
                }
            }

            {
                D3D11_DEPTH_STENCIL_DESC desc{};
                desc.DepthEnable = FALSE;
                desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
                desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
                desc.StencilEnable = FALSE;
                desc.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
                desc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
                desc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
                desc.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
                desc.BackFace = desc.FrontFace;
                if (FAILED(a_bd->device->CreateDepthStencilState(&desc, &a_bd->depthStencilState))) {
                    return false;
                }
            }

            {
                D3D11_SAMPLER_DESC desc{};
                desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                desc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
                desc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
                desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
                desc.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
                if (FAILED(a_bd->device->CreateSamplerState(&desc, &a_bd->samplerLinear))) {
                    return false;
                }
            }

            if (CreateDynamicBuffer(a_bd->device, static_cast<UINT>(kInitialVbVertices) * sizeof(ImDrawVert), D3D11_BIND_VERTEX_BUFFER, &a_bd->vb)) {
                a_bd->vbCapacity = kInitialVbVertices;
            }
            if (CreateDynamicBuffer(a_bd->device, static_cast<UINT>(kInitialIbIndices) * sizeof(ImDrawIdx), D3D11_BIND_INDEX_BUFFER, &a_bd->ib)) {
                a_bd->ibCapacity = kInitialIbIndices;
            }
            return true;
        }

        void UpdateProjectionMatrixIfNeeded(BackendState* a_bd, const ImDrawData* a_drawData, bool a_force)
        {
            if (!a_bd || !a_bd->cb || !a_drawData) {
                return;
            }
            const bool changed = !a_bd->cbValid ||
                                 a_bd->cbDispPos.x != a_drawData->DisplayPos.x ||
                                 a_bd->cbDispPos.y != a_drawData->DisplayPos.y ||
                                 a_bd->cbDispSize.x != a_drawData->DisplaySize.x ||
                                 a_bd->cbDispSize.y != a_drawData->DisplaySize.y;
            if (!changed && !a_force) {
                return;
            }
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (a_bd->context->Map(a_bd->cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped) == S_OK) {
                auto*       cb = static_cast<VertexConstantBuffer*>(mapped.pData);
                const float L = a_drawData->DisplayPos.x;
                const float R = a_drawData->DisplayPos.x + a_drawData->DisplaySize.x;
                const float T = a_drawData->DisplayPos.y;
                const float B = a_drawData->DisplayPos.y + a_drawData->DisplaySize.y;
                const float mvp[4][4] = {
                    { 2.0f / (R - L), 0.0f, 0.0f, 0.0f },
                    { 0.0f, 2.0f / (T - B), 0.0f, 0.0f },
                    { 0.0f, 0.0f, 0.5f, 0.0f },
                    { (R + L) / (L - R), (T + B) / (B - T), 0.5f, 1.0f },
                };
                std::memcpy(&cb->mvp, mvp, sizeof(mvp));
                a_bd->context->Unmap(a_bd->cb, 0);
                a_bd->cbDispPos = a_drawData->DisplayPos;
                a_bd->cbDispSize = a_drawData->DisplaySize;
                a_bd->cbValid = true;
            }
        }

        void SetupRenderState(BackendState* a_bd, const ImDrawData* a_drawData, bool a_clearExtraStages, bool a_hadGS, bool a_hadHS, bool a_hadDS)
        {
            ID3D11DeviceContext* ctx = a_bd->context;

            D3D11_VIEWPORT vp{};
            vp.Width = static_cast<float>(static_cast<int>(a_drawData->DisplaySize.x * a_drawData->FramebufferScale.x + 0.5f));
            vp.Height = static_cast<float>(static_cast<int>(a_drawData->DisplaySize.y * a_drawData->FramebufferScale.y + 0.5f));
            vp.MinDepth = 0.0f;
            vp.MaxDepth = 1.0f;
            ctx->RSSetViewports(1, &vp);

            UpdateProjectionMatrixIfNeeded(a_bd, a_drawData, false);

            const UINT stride = sizeof(ImDrawVert);
            const UINT offset = 0;
            ctx->IASetInputLayout(a_bd->inputLayout);
            ctx->IASetVertexBuffers(0, 1, &a_bd->vb, &stride, &offset);
            ctx->IASetIndexBuffer(a_bd->ib, sizeof(ImDrawIdx) == 2 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT, 0);
            ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ctx->VSSetShader(a_bd->vs, nullptr, 0);
            ctx->VSSetConstantBuffers(0, 1, &a_bd->cb);
            ctx->PSSetShader(a_bd->ps, nullptr, 0);
            ctx->PSSetSamplers(0, 1, &a_bd->samplerLinear);
            if (a_clearExtraStages) {
                if (a_hadGS) {
                    ctx->GSSetShader(nullptr, nullptr, 0);
                }
                if (a_hadHS) {
                    ctx->HSSetShader(nullptr, nullptr, 0);
                }
                if (a_hadDS) {
                    ctx->DSSetShader(nullptr, nullptr, 0);
                }
            }

            constexpr float kBlendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            ctx->OMSetBlendState(a_bd->blendState, kBlendFactor, 0xffffffff);
            ctx->OMSetDepthStencilState(a_bd->depthStencilState, 0);
            ctx->RSSetState(a_bd->rasterizerState);
        }
    }

    bool Dx11ImGuiBackend::Init(ID3D11Device* a_device, ID3D11DeviceContext* a_context)
    {
        if (!a_device || !a_context || !ImGui::GetCurrentContext()) {
            return false;
        }
        ImGuiIO& io = ImGui::GetIO();
        if (io.BackendRendererUserData != nullptr) {
            return true;
        }

        auto* bd = new BackendState();
        bd->device = a_device;
        bd->context = a_context;
        bd->device->AddRef();
        bd->context->AddRef();

        io.BackendRendererUserData = bd;
        io.BackendRendererName = "pwp_fast_dx11";
        io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;

        ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();
        platformIO.Renderer_TextureMaxWidth = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;
        platformIO.Renderer_TextureMaxHeight = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;

        return CreateDeviceObjects(bd);
    }

    void Dx11ImGuiBackend::Shutdown()
    {
        BackendState* bd = GetBackend();
        if (!bd) {
            return;
        }
        InvalidateDeviceObjects(bd);
        if (bd->context) {
            bd->context->Release();
        }
        if (bd->device) {
            bd->device->Release();
        }

        ImGuiIO& io = ImGui::GetIO();
        io.BackendRendererName = nullptr;
        io.BackendRendererUserData = nullptr;
        io.BackendFlags &= ~(ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures);
        ImGui::GetPlatformIO().ClearRendererHandlers();
        delete bd;
    }

    void Dx11ImGuiBackend::NewFrame()
    {
        BackendState* bd = GetBackend();
        if (bd && !bd->vs) {
            CreateDeviceObjects(bd);
        }
    }

    void Dx11ImGuiBackend::RenderDrawData(ImDrawData* a_drawData)
    {
        if (!a_drawData || a_drawData->DisplaySize.x <= 0.0f || a_drawData->DisplaySize.y <= 0.0f) {
            return;
        }
        BackendState* bd = GetBackend();
        if (!bd || !bd->device || !bd->context) {
            return;
        }

        if (a_drawData->Textures != nullptr) {
            for (ImTextureData* tex : *a_drawData->Textures) {
                if (tex && tex->Status != ImTextureStatus_OK) {
                    UpdateTexture(bd, tex);
                }
            }
        }

        if (a_drawData->TotalVtxCount <= 0 || a_drawData->TotalIdxCount <= 0) {
            return;
        }

        if (!bd->vb || bd->vbCapacity < a_drawData->TotalVtxCount) {
            if (bd->vb) {
                bd->vb->Release();
                bd->vb = nullptr;
            }
            const int newCap = std::max(kInitialVbVertices, a_drawData->TotalVtxCount + 16384);
            if (!CreateDynamicBuffer(bd->device, static_cast<UINT>(newCap) * sizeof(ImDrawVert), D3D11_BIND_VERTEX_BUFFER, &bd->vb)) {
                bd->vbCapacity = 0;
                return;
            }
            bd->vbCapacity = newCap;
            bd->vbCursor = 0;
        }
        if (!bd->ib || bd->ibCapacity < a_drawData->TotalIdxCount) {
            if (bd->ib) {
                bd->ib->Release();
                bd->ib = nullptr;
            }
            const int newCap = std::max(kInitialIbIndices, a_drawData->TotalIdxCount + 32768);
            if (!CreateDynamicBuffer(bd->device, static_cast<UINT>(newCap) * sizeof(ImDrawIdx), D3D11_BIND_INDEX_BUFFER, &bd->ib)) {
                bd->ibCapacity = 0;
                return;
            }
            bd->ibCapacity = newCap;
            bd->ibCursor = 0;
        }

        ID3D11DeviceContext* ctx = bd->context;

        int       frameVtxOffset = 0;
        D3D11_MAP vbMapType = D3D11_MAP_WRITE_NO_OVERWRITE;
        if (bd->vbCursor + a_drawData->TotalVtxCount <= bd->vbCapacity) {
            frameVtxOffset = bd->vbCursor;
        } else {
            vbMapType = D3D11_MAP_WRITE_DISCARD;
            bd->vbCursor = 0;
            frameVtxOffset = 0;
        }

        D3D11_MAPPED_SUBRESOURCE vtxRes{};
        HRESULT hrVb = ctx->Map(bd->vb, 0, vbMapType, 0, &vtxRes);
        if (FAILED(hrVb) && vbMapType == D3D11_MAP_WRITE_NO_OVERWRITE) {
            bd->vbCursor = 0;
            frameVtxOffset = 0;
            hrVb = ctx->Map(bd->vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &vtxRes);
        }
        if (FAILED(hrVb)) {
            return;
        }

        int       frameIdxOffset = 0;
        D3D11_MAP ibMapType = D3D11_MAP_WRITE_NO_OVERWRITE;
        if (bd->ibCursor + a_drawData->TotalIdxCount <= bd->ibCapacity) {
            frameIdxOffset = bd->ibCursor;
        } else {
            ibMapType = D3D11_MAP_WRITE_DISCARD;
            bd->ibCursor = 0;
            frameIdxOffset = 0;
        }

        D3D11_MAPPED_SUBRESOURCE idxRes{};
        HRESULT hrIb = ctx->Map(bd->ib, 0, ibMapType, 0, &idxRes);
        if (FAILED(hrIb) && ibMapType == D3D11_MAP_WRITE_NO_OVERWRITE) {
            bd->ibCursor = 0;
            frameIdxOffset = 0;
            hrIb = ctx->Map(bd->ib, 0, D3D11_MAP_WRITE_DISCARD, 0, &idxRes);
        }
        if (FAILED(hrIb)) {
            ctx->Unmap(bd->vb, 0);
            return;
        }

        auto* vtxDst = static_cast<ImDrawVert*>(vtxRes.pData) + frameVtxOffset;
        auto* idxDst = static_cast<ImDrawIdx*>(idxRes.pData) + frameIdxOffset;
        for (const ImDrawList* drawList : a_drawData->CmdLists) {
            const std::size_t vBytes = static_cast<std::size_t>(drawList->VtxBuffer.Size) * sizeof(ImDrawVert);
            const std::size_t iBytes = static_cast<std::size_t>(drawList->IdxBuffer.Size) * sizeof(ImDrawIdx);
            if (vBytes > 0) {
                std::memcpy(vtxDst, drawList->VtxBuffer.Data, vBytes);
            }
            if (iBytes > 0) {
                std::memcpy(idxDst, drawList->IdxBuffer.Data, iBytes);
            }
            vtxDst += drawList->VtxBuffer.Size;
            idxDst += drawList->IdxBuffer.Size;
        }
        ctx->Unmap(bd->vb, 0);
        ctx->Unmap(bd->ib, 0);
        bd->vbCursor = frameVtxOffset + a_drawData->TotalVtxCount;
        bd->ibCursor = frameIdxOffset + a_drawData->TotalIdxCount;

        struct BackupState
        {
            UINT                     ScissorRectsCount{ D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE };
            UINT                     ViewportsCount{ D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE };
            D3D11_RECT               ScissorRects[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
            D3D11_VIEWPORT           Viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
            ID3D11RasterizerState*   RS{ nullptr };
            ID3D11BlendState*        BlendState{ nullptr };
            FLOAT                    BlendFactor[4]{};
            UINT                     SampleMask{ 0 };
            UINT                     StencilRef{ 0 };
            ID3D11DepthStencilState* DepthStencilState{ nullptr };
            ID3D11ShaderResourceView* PSShaderResource{ nullptr };
            ID3D11SamplerState*      PSSampler{ nullptr };
            ID3D11PixelShader*       PS{ nullptr };
            ID3D11VertexShader*      VS{ nullptr };
            ID3D11GeometryShader*    GS{ nullptr };
            ID3D11HullShader*        HS{ nullptr };
            ID3D11DomainShader*      DS{ nullptr };
            D3D11_PRIMITIVE_TOPOLOGY PrimitiveTopology{ D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED };
            ID3D11Buffer*            IndexBuffer{ nullptr };
            ID3D11Buffer*            VertexBuffer{ nullptr };
            ID3D11Buffer*            VSConstantBuffer{ nullptr };
            UINT                     IndexBufferOffset{ 0 };
            UINT                     VertexBufferStride{ 0 };
            UINT                     VertexBufferOffset{ 0 };
            DXGI_FORMAT              IndexBufferFormat{ DXGI_FORMAT_UNKNOWN };
            ID3D11InputLayout*       InputLayout{ nullptr };
        } old;

        ctx->RSGetScissorRects(&old.ScissorRectsCount, old.ScissorRects);
        ctx->RSGetViewports(&old.ViewportsCount, old.Viewports);
        ctx->RSGetState(&old.RS);
        ctx->OMGetBlendState(&old.BlendState, old.BlendFactor, &old.SampleMask);
        ctx->OMGetDepthStencilState(&old.DepthStencilState, &old.StencilRef);
        ctx->PSGetShaderResources(0, 1, &old.PSShaderResource);
        ctx->PSGetSamplers(0, 1, &old.PSSampler);
        ctx->PSGetShader(&old.PS, nullptr, nullptr);
        ctx->VSGetShader(&old.VS, nullptr, nullptr);
        ctx->VSGetConstantBuffers(0, 1, &old.VSConstantBuffer);
        ctx->GSGetShader(&old.GS, nullptr, nullptr);
        ctx->HSGetShader(&old.HS, nullptr, nullptr);
        ctx->DSGetShader(&old.DS, nullptr, nullptr);
        ctx->IAGetPrimitiveTopology(&old.PrimitiveTopology);
        ctx->IAGetIndexBuffer(&old.IndexBuffer, &old.IndexBufferFormat, &old.IndexBufferOffset);
        ctx->IAGetVertexBuffers(0, 1, &old.VertexBuffer, &old.VertexBufferStride, &old.VertexBufferOffset);
        ctx->IAGetInputLayout(&old.InputLayout);

        SetupRenderState(bd, a_drawData, true, old.GS != nullptr, old.HS != nullptr, old.DS != nullptr);

        int                       globalIdxOffset = 0;
        int                       globalVtxOffset = 0;
        const ImVec2              clipOff = a_drawData->DisplayPos;
        const ImVec2              clipScale = a_drawData->FramebufferScale;
        ID3D11ShaderResourceView* boundSrv = nullptr;

        for (const ImDrawList* drawList : a_drawData->CmdLists) {
            for (int cmdI = 0; cmdI < drawList->CmdBuffer.Size; ++cmdI) {
                const ImDrawCmd* pcmd = &drawList->CmdBuffer[cmdI];
                if (pcmd->UserCallback != nullptr) {
                    if (pcmd->UserCallback == ImDrawCallback_ResetRenderState) {
                        SetupRenderState(bd, a_drawData, false, false, false, false);
                        boundSrv = nullptr;
                    } else {
                        pcmd->UserCallback(drawList, pcmd);
                        boundSrv = nullptr;
                    }
                    continue;
                }
                const ImVec2 clipMin((pcmd->ClipRect.x - clipOff.x) * clipScale.x, (pcmd->ClipRect.y - clipOff.y) * clipScale.y);
                const ImVec2 clipMax((pcmd->ClipRect.z - clipOff.x) * clipScale.x, (pcmd->ClipRect.w - clipOff.y) * clipScale.y);
                if (clipMax.x <= clipMin.x || clipMax.y <= clipMin.y) {
                    continue;
                }
                const D3D11_RECT r = {
                    static_cast<LONG>(clipMin.x),
                    static_cast<LONG>(clipMin.y),
                    static_cast<LONG>(clipMax.x),
                    static_cast<LONG>(clipMax.y)
                };
                ctx->RSSetScissorRects(1, &r);
                auto* texSrv = reinterpret_cast<ID3D11ShaderResourceView*>(pcmd->GetTexID());
                if (!texSrv) {
                    continue;
                }
                if (texSrv != boundSrv) {
                    ctx->PSSetShaderResources(0, 1, &texSrv);
                    boundSrv = texSrv;
                }
                ctx->DrawIndexed(
                    pcmd->ElemCount,
                    static_cast<UINT>(frameIdxOffset) + pcmd->IdxOffset + static_cast<UINT>(globalIdxOffset),
                    static_cast<INT>(frameVtxOffset) + static_cast<INT>(pcmd->VtxOffset) + globalVtxOffset);
            }
            globalIdxOffset += drawList->IdxBuffer.Size;
            globalVtxOffset += drawList->VtxBuffer.Size;
        }

        ctx->RSSetScissorRects(old.ScissorRectsCount, old.ScissorRects);
        ctx->RSSetViewports(old.ViewportsCount, old.Viewports);
        ctx->RSSetState(old.RS);
        if (old.RS) {
            old.RS->Release();
        }
        ctx->OMSetBlendState(old.BlendState, old.BlendFactor, old.SampleMask);
        if (old.BlendState) {
            old.BlendState->Release();
        }
        ctx->OMSetDepthStencilState(old.DepthStencilState, old.StencilRef);
        if (old.DepthStencilState) {
            old.DepthStencilState->Release();
        }
        ctx->PSSetShaderResources(0, 1, &old.PSShaderResource);
        if (old.PSShaderResource) {
            old.PSShaderResource->Release();
        }
        ctx->PSSetSamplers(0, 1, &old.PSSampler);
        if (old.PSSampler) {
            old.PSSampler->Release();
        }
        ctx->PSSetShader(old.PS, nullptr, 0);
        if (old.PS) {
            old.PS->Release();
        }
        ctx->VSSetShader(old.VS, nullptr, 0);
        if (old.VS) {
            old.VS->Release();
        }
        ctx->VSSetConstantBuffers(0, 1, &old.VSConstantBuffer);
        if (old.VSConstantBuffer) {
            old.VSConstantBuffer->Release();
        }
        if (old.GS) {
            ctx->GSSetShader(old.GS, nullptr, 0);
            old.GS->Release();
        }
        if (old.HS) {
            ctx->HSSetShader(old.HS, nullptr, 0);
            old.HS->Release();
        }
        if (old.DS) {
            ctx->DSSetShader(old.DS, nullptr, 0);
            old.DS->Release();
        }
        ctx->IASetPrimitiveTopology(old.PrimitiveTopology);
        ctx->IASetIndexBuffer(old.IndexBuffer, old.IndexBufferFormat, old.IndexBufferOffset);
        if (old.IndexBuffer) {
            old.IndexBuffer->Release();
        }
        ctx->IASetVertexBuffers(0, 1, &old.VertexBuffer, &old.VertexBufferStride, &old.VertexBufferOffset);
        if (old.VertexBuffer) {
            old.VertexBuffer->Release();
        }
        ctx->IASetInputLayout(old.InputLayout);
        if (old.InputLayout) {
            old.InputLayout->Release();
        }
    }
}
