#include "d3d11_renderer.h"

#include <d3dcompiler.h>

#include <algorithm>

#include <array>
#include <cstddef>
#include <cstdint>

namespace
{
    struct DrawConstants
    {
        float rectangle[4];
        float tint[4];
    };

    constexpr char ShaderSource[] = R"(
cbuffer DrawConstants : register(b0)
{
    float4 rectangle;
    float4 tint;
};

struct VertexOutput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VertexOutput VSMain(uint vertexId : SV_VertexID)
{
    const float2 corners[4] =
    {
        float2(0.0, 0.0),
        float2(1.0, 0.0),
        float2(0.0, 1.0),
        float2(1.0, 1.0)
    };

    const float2 localPosition = corners[vertexId];
    const float2 screenPosition = rectangle.xy + localPosition * rectangle.zw;

    VertexOutput output;
    output.position = float4(
        screenPosition.x * 2.0 - 1.0,
        1.0 - screenPosition.y * 2.0,
        0.0,
        1.0);
    output.uv = localPosition;
    return output;
}

Texture2D desktopTexture : register(t0);
SamplerState desktopSampler : register(s0);

float4 PSMain(VertexOutput input) : SV_TARGET
{
    if (tint.a < 0.5) return float4(tint.rgb, 1.0);
    return desktopTexture.Sample(desktopSampler, input.uv);
}
)";

    void WriteShaderDiagnostics(ID3DBlob* diagnostics)
    {
        if (diagnostics != nullptr && diagnostics->GetBufferPointer() != nullptr)
        {
            OutputDebugStringA(
                static_cast<const char*>(diagnostics->GetBufferPointer()));
        }
    }
}

bool D3D11Renderer::Initialise(HWND window, std::wstring& error)
{
    RECT clientRectangle{};
    if (!GetClientRect(window, &clientRectangle))
    {
        error = L"Could not read the Host window dimensions.";
        return false;
    }

    width_ = static_cast<UINT>(clientRectangle.right - clientRectangle.left);
    height_ = static_cast<UINT>(clientRectangle.bottom - clientRectangle.top);

    if (width_ == 0 || height_ == 0)
    {
        error = L"The Host window has an invalid size.";
        return false;
    }

    DXGI_SWAP_CHAIN_DESC swapChainDescription{};
    swapChainDescription.BufferDesc.Width = width_;
    swapChainDescription.BufferDesc.Height = height_;
    swapChainDescription.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDescription.SampleDesc.Count = 1;
    swapChainDescription.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    // Use the modern flip-model swap chain. The legacy DISCARD model adds
    // an extra blit-style presentation path through DWM and is a poor fit for
    // a low-latency, continuously updated desktop compositor.
    swapChainDescription.BufferCount = 2;
    swapChainDescription.OutputWindow = window;
    swapChainDescription.Windowed = TRUE;
    swapChainDescription.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    // A waitable flip-model chain lets the render loop begin work only when
    // the presentation queue has room, avoiding multiple frames of queued latency.
    swapChainDescription.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    constexpr D3D_FEATURE_LEVEL requestedFeatureLevels[] =
    {
        D3D_FEATURE_LEVEL_11_0
    };

    D3D_FEATURE_LEVEL createdFeatureLevel{};
    const HRESULT deviceResult = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        requestedFeatureLevels,
        static_cast<UINT>(std::size(requestedFeatureLevels)),
        D3D11_SDK_VERSION,
        &swapChainDescription,
        swapChain_.GetAddressOf(),
        device_.GetAddressOf(),
        &createdFeatureLevel,
        context_.GetAddressOf());

    if (FAILED(deviceResult))
    {
        error = L"Direct3D 11 device creation failed. Check the graphics driver.";
        return false;
    }

    // Keep at most one frame queued for presentation. This is preferable for an
    // interactive live compositor, where freshness matters more than throughput.
    HRESULT result = swapChain_.As(&swapChain2_);
    if (FAILED(result))
    {
        error = L"Could not access the low-latency DXGI swap-chain interface.";
        return false;
    }

    result = swapChain2_->SetMaximumFrameLatency(1);
    if (FAILED(result))
    {
        error = L"Could not limit the presentation queue to one frame.";
        return false;
    }

    frameLatencyWaitableObject_ = swapChain2_->GetFrameLatencyWaitableObject();
    if (frameLatencyWaitableObject_ == nullptr)
    {
        error = L"Could not obtain the Direct3D frame-latency waitable object.";
        return false;
    }

    Microsoft::WRL::ComPtr<ID3DBlob> vertexBytecode;
    Microsoft::WRL::ComPtr<ID3DBlob> pixelBytecode;
    Microsoft::WRL::ComPtr<ID3DBlob> diagnostics;

    result = D3DCompile(
        ShaderSource,
        sizeof(ShaderSource) - 1,
        "MosaicTestShader",
        nullptr,
        nullptr,
        "VSMain",
        "vs_4_0",
        D3DCOMPILE_ENABLE_STRICTNESS,
        0,
        vertexBytecode.GetAddressOf(),
        diagnostics.GetAddressOf());

    if (FAILED(result))
    {
        WriteShaderDiagnostics(diagnostics.Get());
        error = L"Could not compile the Direct3D vertex shader.";
        return false;
    }

    diagnostics.Reset();
    result = D3DCompile(
        ShaderSource,
        sizeof(ShaderSource) - 1,
        "MosaicTestShader",
        nullptr,
        nullptr,
        "PSMain",
        "ps_4_0",
        D3DCOMPILE_ENABLE_STRICTNESS,
        0,
        pixelBytecode.GetAddressOf(),
        diagnostics.GetAddressOf());

    if (FAILED(result))
    {
        WriteShaderDiagnostics(diagnostics.Get());
        error = L"Could not compile the Direct3D pixel shader.";
        return false;
    }

    result = device_->CreateVertexShader(
        vertexBytecode->GetBufferPointer(),
        vertexBytecode->GetBufferSize(),
        nullptr,
        vertexShader_.GetAddressOf());

    if (FAILED(result))
    {
        error = L"Could not create the Direct3D vertex shader.";
        return false;
    }

    result = device_->CreatePixelShader(
        pixelBytecode->GetBufferPointer(),
        pixelBytecode->GetBufferSize(),
        nullptr,
        pixelShader_.GetAddressOf());

    if (FAILED(result))
    {
        error = L"Could not create the Direct3D pixel shader.";
        return false;
    }

    D3D11_BUFFER_DESC constantsDescription{};
    constantsDescription.ByteWidth = sizeof(DrawConstants);
    constantsDescription.Usage = D3D11_USAGE_DEFAULT;
    constantsDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;

    result = device_->CreateBuffer(
        &constantsDescription,
        nullptr,
        constantsBuffer_.GetAddressOf());

    if (FAILED(result))
    {
        error = L"Could not create the renderer's constants buffer.";
        return false;
    }

    D3D11_SAMPLER_DESC samplerDescription{};
    samplerDescription.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    samplerDescription.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDescription.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDescription.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDescription.MaxLOD = D3D11_FLOAT32_MAX;
    result = device_->CreateSamplerState(&samplerDescription, samplerState_.GetAddressOf());
    if (FAILED(result))
    {
        error = L"Could not create the desktop texture sampler.";
        return false;
    }

    if (!CreateRenderTarget())
    {
        error = L"Could not create the Direct3D render target.";
        return false;
    }

    return true;
}

bool D3D11Renderer::CreateRenderTarget()
{
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;

    const HRESULT result = swapChain_->GetBuffer(
        0,
        IID_PPV_ARGS(backBuffer.GetAddressOf()));

    if (FAILED(result))
    {
        return false;
    }

    return SUCCEEDED(device_->CreateRenderTargetView(
        backBuffer.Get(),
        nullptr,
        renderTarget_.GetAddressOf()));
}

bool D3D11Renderer::Resize(UINT width, UINT height)
{
    if (!swapChain_ || width == 0 || height == 0)
    {
        return false;
    }

    if (width == width_ && height == height_)
    {
        return true;
    }

    renderTarget_.Reset();

    const HRESULT resizeResult = swapChain_->ResizeBuffers(
        0,
        width,
        height,
        DXGI_FORMAT_UNKNOWN,
        0);

    if (FAILED(resizeResult))
    {
        return false;
    }

    width_ = width;
    height_ = height;
    return CreateRenderTarget();
}

void D3D11Renderer::DrawRegion(
    float x,
    float y,
    float width,
    float height,
    float red,
    float green,
    float blue,
    bool useTexture)
{
    const DrawConstants constants{
        {x, y, width, height},
        {red, green, blue, useTexture ? 1.0f : 0.0f}
    };

    context_->UpdateSubresource(
        constantsBuffer_.Get(),
        0,
        nullptr,
        &constants,
        0,
        0);

    context_->Draw(4, 0);
}

void D3D11Renderer::Render(ID3D11ShaderResourceView* desktopTexture,
    bool singleSource, ID3D11ShaderResourceView* remoteTexture)
{
    if (!IsReady()) return;

    constexpr float background[] = {0.035f, 0.04f, 0.05f, 1.0f};
    context_->OMSetRenderTargets(1, renderTarget_.GetAddressOf(), nullptr);
    context_->ClearRenderTargetView(renderTarget_.Get(), background);

    const D3D11_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(width_),
        static_cast<float>(height_), 0.0f, 1.0f};
    context_->RSSetViewports(1, &viewport);
    context_->IASetInputLayout(nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context_->VSSetShader(vertexShader_.Get(), nullptr, 0);
    context_->PSSetShader(pixelShader_.Get(), nullptr, 0);
    ID3D11Buffer* constantsBuffer = constantsBuffer_.Get();
    context_->VSSetConstantBuffers(0, 1, &constantsBuffer);
    context_->PSSetConstantBuffers(0, 1, &constantsBuffer);
    ID3D11SamplerState* sampler = samplerState_.Get();
    context_->PSSetSamplers(0, 1, &sampler);

    const auto dimensions = [](ID3D11ShaderResourceView* view, UINT& width, UINT& height)
    {
        width = height = 0;
        if (!view) return;
        Microsoft::WRL::ComPtr<ID3D11Resource> resource;
        view->GetResource(resource.GetAddressOf());
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        if (SUCCEEDED(resource.As(&texture)))
        {
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            width = desc.Width;
            height = desc.Height;
        }
    };

    const auto fitRectangle = [this](const mosaic::layout::NormalizedRect& bounds,
        mosaic::layout::FitMode fitMode, UINT sourceWidth, UINT sourceHeight)
    {
        auto fitted = bounds;
        if (fitMode != mosaic::layout::FitMode::Contain
            || sourceWidth == 0 || sourceHeight == 0) return fitted;

        const float sourceAspect = static_cast<float>(sourceWidth)
            / static_cast<float>(sourceHeight);
        const float panelPixelWidth = bounds.width * static_cast<float>(width_);
        const float panelPixelHeight = bounds.height * static_cast<float>(height_);
        const float panelAspect = panelPixelWidth / panelPixelHeight;
        if (sourceAspect > panelAspect)
        {
            fitted.height = (panelPixelWidth / sourceAspect) / static_cast<float>(height_);
            fitted.y += (bounds.height - fitted.height) * 0.5f;
        }
        else
        {
            fitted.width = (panelPixelHeight * sourceAspect) / static_cast<float>(width_);
            fitted.x += (bounds.width - fitted.width) * 0.5f;
        }
        return fitted;
    };

    UINT desktopWidth = 0, desktopHeight = 0, remoteWidth = 0, remoteHeight = 0;
    dimensions(desktopTexture, desktopWidth, desktopHeight);
    dimensions(remoteTexture, remoteWidth, remoteHeight);

    if (singleSource)
    {
        ID3D11ShaderResourceView* view = desktopTexture;
        context_->PSSetShaderResources(0, 1, &view);
        const mosaic::layout::NormalizedRect canvas{0.0f, 0.0f, 1.0f, 1.0f};
        if (desktopTexture && desktopWidth && desktopHeight)
        {
            const auto fitted = fitRectangle(canvas, mosaic::layout::FitMode::Contain,
                desktopWidth, desktopHeight);
            DrawRegion(fitted.x, fitted.y, fitted.width, fitted.height, 1, 1, 1, true);
        }
        else DrawRegion(0, 0, 1, 1, 0.07f, 0.08f, 0.10f, false);
    }
    else
    {
        for (const auto& region : layout_.regions)
        {
            ID3D11ShaderResourceView* selectedTexture = nullptr;
            UINT sourceWidth = 0, sourceHeight = 0;
            if (region.sourceId == "host-desktop")
            {
                selectedTexture = desktopTexture;
                sourceWidth = desktopWidth;
                sourceHeight = desktopHeight;
            }
            else if (region.sourceId == "remote-laptop")
            {
                selectedTexture = remoteTexture;
                sourceWidth = remoteWidth;
                sourceHeight = remoteHeight;
            }

            context_->PSSetShaderResources(0, 1, &selectedTexture);
            if (selectedTexture && sourceWidth && sourceHeight)
            {
                const auto fitted = fitRectangle(region.bounds, region.fitMode,
                    sourceWidth, sourceHeight);
                DrawRegion(fitted.x, fitted.y, fitted.width, fitted.height, 1, 1, 1, true);
            }
            else if (region.sourceId == "host-desktop")
            {
                DrawRegion(region.bounds.x, region.bounds.y, region.bounds.width,
                    region.bounds.height, 0.07f, 0.08f, 0.10f, false);
            }
            else if (region.sourceId == "remote-laptop")
            {
                DrawRegion(region.bounds.x, region.bounds.y, region.bounds.width,
                    region.bounds.height, 0.38f, 0.34f, 0.25f, false);
            }
            else
            {
                DrawRegion(region.bounds.x, region.bounds.y, region.bounds.width,
                    region.bounds.height, 0.34f, 0.25f, 0.38f, false);
            }
        }
    }

    ID3D11ShaderResourceView* noView = nullptr;
    context_->PSSetShaderResources(0, 1, &noView);
    swapChain_->Present(1, 0);
}

ID3D11Device* D3D11Renderer::GetDevice() const noexcept
{
    return device_.Get();
}

UINT D3D11Renderer::OutputWidth() const noexcept
{
    return width_;
}

UINT D3D11Renderer::OutputHeight() const noexcept
{
    return height_;
}

ID3D11DeviceContext* D3D11Renderer::GetContext() const noexcept
{
    return context_.Get();
}

bool D3D11Renderer::WaitForFrame() const noexcept
{
    if (frameLatencyWaitableObject_ == nullptr)
        return true;

    // Wake for either a free presentation slot or queued window messages.
    // Returning false for messages lets the normal Win32 pump handle them first.
    const DWORD result = MsgWaitForMultipleObjectsEx(
        1,
        &frameLatencyWaitableObject_,
        INFINITE,
        QS_ALLINPUT,
        MWMO_INPUTAVAILABLE);

    return result == WAIT_OBJECT_0;
}

bool D3D11Renderer::SetLayout(const mosaic::layout::Layout& layout)
{
    if (!mosaic::layout::Validate(layout))
        return false;

    layout_ = layout;
    std::stable_sort(layout_.regions.begin(), layout_.regions.end(),
        [](const mosaic::layout::Region& left, const mosaic::layout::Region& right)
        {
            return left.zOrder < right.zOrder;
        });
    return true;
}

bool D3D11Renderer::IsReady() const noexcept
{
    return device_ != nullptr
        && context_ != nullptr
        && swapChain_ != nullptr
        && renderTarget_ != nullptr
        && vertexShader_ != nullptr
        && pixelShader_ != nullptr
        && constantsBuffer_ != nullptr
        && samplerState_ != nullptr;
}
