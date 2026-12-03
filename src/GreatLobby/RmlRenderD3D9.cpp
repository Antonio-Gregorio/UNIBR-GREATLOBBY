#include "GreatLobby/RmlRenderD3D9.h"

#include "Core/Formats/PngImage.h"
#include "Core/logger.h"

#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Core.h>

#include <cstring>

namespace {

constexpr DWORD kFvf = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
constexpr float kDepthRange = 10000.0f;

D3DCOLOR ToD3D(const Rml::ColourbPremultiplied& colour)
{
	return D3DCOLOR_ARGB(colour.alpha, colour.red, colour.green, colour.blue);
}

bool ReadFile(const Rml::String& path, std::vector<uint8_t>& out)
{
	Rml::FileInterface* const files = Rml::GetFileInterface();
	const Rml::FileHandle file = files->Open(path);

	if (file == 0)
		return false;

	const size_t size = files->Length(file);
	out.resize(size);
	const size_t read = size == 0 ? 0 : files->Read(out.data(), size, file);
	files->Close(file);

	return read == size && size != 0;
}

void Premultiply(std::vector<uint8_t>& bgra)
{
	for (size_t i = 0; i + 3 < bgra.size(); i += 4)
	{
		const unsigned alpha = bgra[i + 3];
		bgra[i + 0] = static_cast<uint8_t>((bgra[i + 0] * alpha + 127) / 255);
		bgra[i + 1] = static_cast<uint8_t>((bgra[i + 1] * alpha + 127) / 255);
		bgra[i + 2] = static_cast<uint8_t>((bgra[i + 2] * alpha + 127) / 255);
	}
}

}

void RmlRenderD3D9::SetDevice(IDirect3DDevice9* device)
{
	m_device = device;
}

void RmlRenderD3D9::OnDeviceLost()
{
	if (m_stateBlock != nullptr)
	{
		m_stateBlock->Release();
		m_stateBlock = nullptr;
	}

	m_openedScene = false;
}

bool RmlRenderD3D9::Begin(IDirect3DDevice9* device, int width, int height)
{
	if (device == nullptr || width <= 0 || height <= 0)
		return false;

	m_device = device;
	m_width = width;
	m_height = height;

	if (m_stateBlock == nullptr)
	{
		if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &m_stateBlock)))
			return false;
	}
	else if (FAILED(m_stateBlock->Capture()))
	{
		return false;
	}

	// As an IM addon the render callback already runs inside IM's scene: BeginScene then fails (a scene is open)
	// and we draw inside it. Only a scene opened here is ended here.
	m_openedScene = SUCCEEDED(device->BeginScene());

	// Shifted by half a pixel: D3D9 samples texel centres at integer + 0.5.
	m_projection = Rml::Matrix4f::ProjectOrtho(0.5f, static_cast<float>(width) + 0.5f, static_cast<float>(height) + 0.5f, 0.5f,
		-kDepthRange, kDepthRange);
	m_transform = Rml::Matrix4f::Identity();
	m_hasTransform = false;

	D3DMATRIX identity = {};
	identity._11 = identity._22 = identity._33 = identity._44 = 1.0f;
	device->SetTransform(D3DTS_VIEW, &identity);
	device->SetTransform(D3DTS_PROJECTION, &identity);

	D3DVIEWPORT9 viewport = { 0, 0, static_cast<DWORD>(width), static_cast<DWORD>(height), 0.0f, 1.0f };
	device->SetViewport(&viewport);

	device->SetVertexShader(nullptr);
	device->SetPixelShader(nullptr);
	device->SetFVF(kFvf);

	device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
	device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
	device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	device->SetRenderState(D3DRS_ZENABLE, FALSE);
	device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
	device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	device->SetRenderState(D3DRS_LIGHTING, FALSE);
	device->SetRenderState(D3DRS_FOGENABLE, FALSE);
	device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
	device->SetRenderState(D3DRS_CLIPPING, TRUE);
	device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
	device->SetRenderState(D3DRS_COLORWRITEENABLE, 0x0f);
	device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
	device->SetRenderState(D3DRS_SHADEMODE, D3DSHADE_GOURAUD);

	device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
	device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	device->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
	device->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
	device->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
	device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
	device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

	device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
	device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
	device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
	device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
	device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
	device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);

	return true;
}

void RmlRenderD3D9::End()
{
	if (m_device == nullptr)
		return;

	if (m_openedScene)
		m_device->EndScene();

	m_openedScene = false;

	if (m_stateBlock != nullptr)
		m_stateBlock->Apply();
}

Rml::CompiledGeometryHandle RmlRenderD3D9::CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices)
{
	Geometry* const geometry = new Geometry();
	geometry->vertices.resize(vertices.size());

	for (size_t i = 0; i < vertices.size(); ++i)
	{
		const Rml::Vertex& in = vertices[i];
		geometry->vertices[i] = { in.position.x, in.position.y, 0.0f, ToD3D(in.colour), in.tex_coord.x, in.tex_coord.y };
	}

	if (vertices.size() <= 0xFFFF)
	{
		geometry->shortIndices.resize(indices.size());

		for (size_t i = 0; i < indices.size(); ++i)
			geometry->shortIndices[i] = static_cast<uint16_t>(indices[i]);
	}
	else
	{
		geometry->longIndices.assign(indices.begin(), indices.end());
	}

	return reinterpret_cast<Rml::CompiledGeometryHandle>(geometry);
}

void RmlRenderD3D9::ApplyMatrix(Rml::Vector2f translation)
{
	Rml::Matrix4f matrix = m_projection;

	if (m_hasTransform)
		matrix *= m_transform;

	matrix *= Rml::Matrix4f::Translate(translation.x, translation.y, 0.0f);

	// RmlUi is column-major for column vectors; D3D9 is row-major for row vectors. The bytes are the same.
	D3DMATRIX world = {};
	memcpy(&world, matrix.data(), sizeof(world));
	m_device->SetTransform(D3DTS_WORLD, &world);
}

void RmlRenderD3D9::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation, Rml::TextureHandle texture)
{
	const Geometry* const geometry = reinterpret_cast<const Geometry*>(handle);

	if (m_device == nullptr || geometry == nullptr || geometry->vertices.empty())
		return;

	ApplyMatrix(translation);

	IDirect3DTexture9* const d3dTexture = reinterpret_cast<IDirect3DTexture9*>(texture);
	m_device->SetTexture(0, d3dTexture);

	if (d3dTexture != nullptr)
	{
		m_device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
		m_device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
	}
	else
	{
		m_device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
		m_device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
	}

	const UINT vertexCount = static_cast<UINT>(geometry->vertices.size());

	if (!geometry->shortIndices.empty())
	{
		m_device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, vertexCount, static_cast<UINT>(geometry->shortIndices.size() / 3),
			geometry->shortIndices.data(), D3DFMT_INDEX16, geometry->vertices.data(), sizeof(Vertex));
	}
	else if (!geometry->longIndices.empty())
	{
		m_device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, vertexCount, static_cast<UINT>(geometry->longIndices.size() / 3),
			geometry->longIndices.data(), D3DFMT_INDEX32, geometry->vertices.data(), sizeof(Vertex));
	}
}

void RmlRenderD3D9::ReleaseGeometry(Rml::CompiledGeometryHandle handle)
{
	delete reinterpret_cast<Geometry*>(handle);
}

IDirect3DTexture9* RmlRenderD3D9::CreateTexture(const uint8_t* bgra, int width, int height)
{
	if (m_device == nullptr || bgra == nullptr || width <= 0 || height <= 0)
		return nullptr;

	IDirect3DTexture9* texture = nullptr;

	if (FAILED(m_device->CreateTexture(static_cast<UINT>(width), static_cast<UINT>(height), 1, 0, D3DFMT_A8R8G8B8,
			D3DPOOL_MANAGED, &texture, nullptr)))
	{
		LOG("GreatLobby: could not create a %dx%d texture", width, height);
		return nullptr;
	}

	D3DLOCKED_RECT locked = {};

	if (FAILED(texture->LockRect(0, &locked, nullptr, 0)))
	{
		texture->Release();
		return nullptr;
	}

	const size_t rowBytes = static_cast<size_t>(width) * 4;

	for (int y = 0; y < height; ++y)
		memcpy(static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch, bgra + y * rowBytes, rowBytes);

	texture->UnlockRect(0);
	return texture;
}

Rml::TextureHandle RmlRenderD3D9::LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source)
{
	std::vector<uint8_t> blob;

	if (!ReadFile(source, blob))
	{
		LOG("GreatLobby: image %s could not be read", source.c_str());
		return 0;
	}

	int width = 0;
	int height = 0;
	std::vector<uint8_t> bgra;

	if (!PngImage::Decode(blob, width, height, bgra))
	{
		LOG("GreatLobby: image %s is not a PNG this build can read", source.c_str());
		return 0;
	}

	Premultiply(bgra);
	IDirect3DTexture9* const texture = CreateTexture(bgra.data(), width, height);

	if (texture == nullptr)
		return 0;

	dimensions = { width, height };
	return reinterpret_cast<Rml::TextureHandle>(texture);
}

Rml::TextureHandle RmlRenderD3D9::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions)
{
	const size_t pixels = static_cast<size_t>(dimensions.x) * static_cast<size_t>(dimensions.y);

	if (source.size() < pixels * 4)
		return 0;

	std::vector<uint8_t> bgra(pixels * 4);

	for (size_t i = 0; i < pixels; ++i)
	{
		bgra[i * 4 + 0] = source[i * 4 + 2];
		bgra[i * 4 + 1] = source[i * 4 + 1];
		bgra[i * 4 + 2] = source[i * 4 + 0];
		bgra[i * 4 + 3] = source[i * 4 + 3];
	}

	return reinterpret_cast<Rml::TextureHandle>(CreateTexture(bgra.data(), dimensions.x, dimensions.y));
}

void RmlRenderD3D9::ReleaseTexture(Rml::TextureHandle texture)
{
	IDirect3DTexture9* const d3dTexture = reinterpret_cast<IDirect3DTexture9*>(texture);

	if (d3dTexture != nullptr)
		d3dTexture->Release();
}

void RmlRenderD3D9::EnableScissorRegion(bool enable)
{
	if (m_device != nullptr)
		m_device->SetRenderState(D3DRS_SCISSORTESTENABLE, enable ? TRUE : FALSE);
}

void RmlRenderD3D9::SetScissorRegion(Rml::Rectanglei region)
{
	if (m_device == nullptr)
		return;

	RECT rect = { region.Left(), region.Top(), region.Right(), region.Bottom() };
	m_device->SetScissorRect(&rect);
}

void RmlRenderD3D9::SetTransform(const Rml::Matrix4f* transform)
{
	m_hasTransform = transform != nullptr;
	m_transform = transform != nullptr ? *transform : Rml::Matrix4f::Identity();
}
