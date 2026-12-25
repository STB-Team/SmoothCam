#pragma once

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

namespace STB::SmoothCamDot
{
	class DotFill
	{
		template <class T>
		using Ptr = Microsoft::WRL::ComPtr<T>;

		// Координаты центра окна нужны для привязки только самой точки к сетке пикселей.
		struct Params
		{
			float xStep, yStep, centerX, centerY;
			float scale, hover, padding[2];
		};
		static_assert(sizeof(Params) == 32);

		static constexpr char source[] = R"(
cbuffer Object : register(b0) { float4x4 matModel; };
cbuffer Frame : register(b1) { float4x4 matProjView; };
cbuffer Dot : register(b2) { float2 stepNdc; float2 viewportCenter; float scale; float hover; };
struct Vertex {
	float4 position : SV_Position;
	nointerpolation float2 center : TEXCOORD0;
	nointerpolation float3 style : TEXCOORD1;
};
Vertex VS(uint id : SV_VertexID) {
	const float2 corners[6] = { float2(-1,-1), float2(1,-1), float2(-1,1),
		float2(-1,1), float2(1,-1), float2(1,1) };
	Vertex v;
	v.position = mul(matProjView, mul(matModel, float4(0,0,0,1)));
	v.style = float3(3.0 * scale, 1.7 * scale, hover);
	v.center = round(viewportCenter + v.position.xy / (stepNdc * max(v.position.w, 1e-8)));
	float2 offset = corners[id] * (v.style.x + 0.5);
	v.position.xy = (v.center - viewportCenter + offset) * stepNdc * v.position.w;
	return v;
}
float4 PS(Vertex v) : SV_Target {
	float d = length(v.position.xy - v.center);
	float2 coverage = saturate(v.style.xy + 0.5 - d);
	if (coverage.x == 0) discard;
	float4 color = v.style.z > 0 ? float4(211,75,75,255) : float4(153,153,153,142);
	return float4(color.rgb * (coverage.y / coverage.x), color.a * coverage.x) / 255.0;
}
)";

		Ptr<ID3D11VertexShader> vertex;
		Ptr<ID3D11PixelShader> pixel;
		Ptr<ID3D11Buffer> params;
		float width{}, height{}, left{}, top{};
		bool hovered{};

		static HRESULT Compile(const char* entry, const char* profile, ID3DBlob** code)
		{
			return D3DCompile(source, sizeof(source) - 1, "SmoothCamDot", nullptr, nullptr, entry, profile, 0, 0, code, nullptr);
		}

	public:
		explicit DotFill(ID3D11Device& device)
		{
			Ptr<ID3DBlob> vs, ps;
			if (FAILED(Compile("VS", "vs_5_0", vs.GetAddressOf())) || FAILED(Compile("PS", "ps_5_0", ps.GetAddressOf())) ||
				FAILED(device.CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, vertex.GetAddressOf())) ||
				FAILED(device.CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, pixel.GetAddressOf())))
				return;
			D3D11_BUFFER_DESC desc{};
			desc.ByteWidth = sizeof(Params);
			desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			device.CreateBuffer(&desc, nullptr, params.GetAddressOf());
		}

		bool Ready() const { return params.Get() != nullptr; }

		template <class Render>
		void Draw(ID3D11DeviceContext& context, bool hit, Render original)
		{
			D3D11_VIEWPORT viewport{};
			UINT count = 1;
			context.RSGetViewports(&count, &viewport);
			if (!Ready() || count != 1 || viewport.Width <= 0 || viewport.Height <= 0) {
				original();
				return;
			}
			if (width != viewport.Width || height != viewport.Height || left != viewport.TopLeftX ||
				top != viewport.TopLeftY || hovered != hit) {
				width = viewport.Width;
				height = viewport.Height;
				left = viewport.TopLeftX;
				top = viewport.TopLeftY;
				hovered = hit;
				const Params data{ 2.f / width, -2.f / height, left + width * 0.5f, top + height * 0.5f,
					height / 1080.f, hit ? 1.f : 0.f, {} };
				context.UpdateSubresource(params.Get(), 0, nullptr, &data, 0, 0);
			}

			// Dot::Render обновляет матрицы b0/b1 и выставляет глубину, смещение и список
			// треугольников. Нулевое окно исключает запись старого ореола в цвет и глубину.
			auto empty = viewport;
			empty.Width = empty.Height = 0;
			context.RSSetViewports(1, &empty);
			original();
			context.RSSetViewports(1, &viewport);

			Ptr<ID3D11VertexShader> oldVS;
			Ptr<ID3D11PixelShader> oldPS;
			Ptr<ID3D11InputLayout> layout;
			Ptr<ID3D11Buffer> oldParams;
			context.IAGetInputLayout(layout.GetAddressOf());
			context.VSGetShader(oldVS.GetAddressOf(), nullptr, nullptr);
			context.PSGetShader(oldPS.GetAddressOf(), nullptr, nullptr);
			context.VSGetConstantBuffers(2, 1, oldParams.GetAddressOf());
			context.IASetInputLayout(nullptr);
			context.VSSetConstantBuffers(2, 1, params.GetAddressOf());
			context.VSSetShader(vertex.Get(), nullptr, 0);
			context.PSSetShader(pixel.Get(), nullptr, 0);
			context.Draw(6, 0);
			context.PSSetShader(oldPS.Get(), nullptr, 0);
			context.VSSetShader(oldVS.Get(), nullptr, 0);
			context.VSSetConstantBuffers(2, 1, oldParams.GetAddressOf());
			context.IASetInputLayout(layout.Get());
		}
	};
}
