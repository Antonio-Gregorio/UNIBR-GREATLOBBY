#pragma once

#include <RmlUi/Core/RenderInterface.h>

#include <d3d9.h>

#include <cstdint>
#include <vector>

// RmlUi drawn with the D3D9 fixed-function pipeline, on top of whatever the game left in the
// back buffer. Textures live in D3DPOOL_MANAGED, so a device reset does not touch them.
class RmlRenderD3D9 final : public Rml::RenderInterface
{
public:
	bool Begin(IDirect3DDevice9* device, int width, int height);
	void End();

	Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
	void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
	void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;

	Rml::TextureHandle LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) override;
	Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) override;
	void ReleaseTexture(Rml::TextureHandle texture) override;

	void EnableScissorRegion(bool enable) override;
	void SetScissorRegion(Rml::Rectanglei region) override;

	void SetTransform(const Rml::Matrix4f* transform) override;

	void SetDevice(IDirect3DDevice9* device);

	// A D3D9 device can only Reset (alt-tab, minimise, resize) once every state block is released.
	void OnDeviceLost();

private:
	struct Vertex
	{
		float x;
		float y;
		float z;
		D3DCOLOR colour;
		float u;
		float v;
	};

	struct Geometry
	{
		std::vector<Vertex> vertices;
		std::vector<uint16_t> shortIndices;
		std::vector<uint32_t> longIndices;
	};

	IDirect3DTexture9* CreateTexture(const uint8_t* bgraPremultiplied, int width, int height);
	void ApplyMatrix(Rml::Vector2f translation);

	IDirect3DDevice9* m_device = nullptr;
	IDirect3DStateBlock9* m_stateBlock = nullptr;
	bool m_openedScene = false;
	int m_width = 0;
	int m_height = 0;
	Rml::Matrix4f m_projection = Rml::Matrix4f::Identity();
	Rml::Matrix4f m_transform = Rml::Matrix4f::Identity();
	bool m_hasTransform = false;
};
