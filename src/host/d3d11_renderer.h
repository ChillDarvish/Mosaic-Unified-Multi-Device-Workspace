#pragma once

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <string>

class D3D11Renderer final
{
public:
    bool Initialise(HWND window, std::wstring& error);
    bool Resize(UINT width, UINT height);
    void Render();

    [[nodiscard]] bool IsReady() const noexcept;
    [[nodiscard]] ID3D11Device* GetDevice() const noexcept;

private:
    bool CreateRenderTarget();

    void DrawRegion(
        float x,
        float y,
        float width,
        float height,
        float red,
        float green,
        float blue);

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> renderTarget_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constantsBuffer_;

    UINT width_ = 0;
    UINT height_ = 0;
};
