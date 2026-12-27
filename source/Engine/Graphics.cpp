#include <Engine/Graphics.h>

#include <Engine/Diagnostics/Log.h>
#include <Engine/Diagnostics/Memory.h>
#include <Engine/Error.h>
#include <Engine/Math/Math.h>

#include <Engine/Rendering/Software/SoftwareRenderer.h>
#ifdef USING_OPENGL
#include <Engine/Rendering/GL/GLRenderer.h>
#endif
#ifdef USING_DIRECT3D
#include <Engine/Rendering/D3D/D3DRenderer.h>
#endif
#include <Engine/Rendering/SDL2/SDL2Renderer.h>

#include <Engine/Bytecode/ScriptManager.h>

bool Graphics::Initialized = false;

HashMap<Texture*>* Graphics::TextureMap = NULL;
std::map<std::string, TextureReference*> Graphics::SpriteSheetTextureMap;
bool Graphics::VsyncEnabled = true;
bool Graphics::PrecompileShaders = false;
int Graphics::MultisamplingEnabled = 0;
int Graphics::FontDPI = 1;
bool Graphics::SupportsShaders = false;
bool Graphics::SupportsBatching = false;
bool Graphics::LayerTileBufferingEnabled = true;
bool Graphics::TextureBlend = false;
bool Graphics::TextureInterpolate = false;
int Graphics::PreferredPixelFormat = PixelFormat_RGBA8888;
int Graphics::TextureFormat = TextureFormat_RGBA8888;
Uint32 Graphics::MaxTextureWidth = 1;
Uint32 Graphics::MaxTextureHeight = 1;
Uint32 Graphics::MaxTextureUnits = 1;
Texture* Graphics::TextureHead = NULL;

std::vector<Shader*> Graphics::Shaders;

std::vector<VertexBuffer*> Graphics::VertexBuffers;
Scene3D Graphics::Scene3Ds[MAX_3D_SCENES];

stack<GraphicsState> Graphics::StateStack;
Matrix4x4 Graphics::ViewMatrixStack[MATRIX_STACK_SIZE];
Matrix4x4 Graphics::ModelMatrixStack[MATRIX_STACK_SIZE];
size_t Graphics::MatrixStackID;

Matrix4x4* Graphics::ViewMatrix;
Matrix4x4* Graphics::ModelMatrix;

Viewport Graphics::CurrentViewport;
Viewport Graphics::BackupViewport;
ClipArea Graphics::CurrentClip;
ClipArea Graphics::BackupClip;

View* Graphics::CurrentView = NULL;

float Graphics::BlendColors[4];
float Graphics::TintColors[4];

int Graphics::BlendMode = BlendMode_NORMAL;
Uint32 Graphics::CompareColor = 0xFF000000U;
int Graphics::TintMode = TintMode_SRC_NORMAL;

bool Graphics::StencilEnabled = false;
int Graphics::StencilTest = StencilTest_Always;
int Graphics::StencilOpPass = StencilOp_Keep;
int Graphics::StencilOpFail = StencilOp_Keep;

Uint16 Graphics::DotPatternX = 0;
Uint16 Graphics::DotPatternY = 0;

int Graphics::DotPatternOffsetX = 0;
int Graphics::DotPatternOffsetY = 0;

Texture* Graphics::FramebufferTexture = NULL;
int Graphics::FramebufferWidth = 0;
int Graphics::FramebufferHeight = 0;

TileScanLine Graphics::TileScanLineBuffer[MAX_FRAMEBUFFER_HEIGHT];
Uint32 Graphics::PaletteColors[MAX_PALETTE_COUNT][0x100];
Uint8 Graphics::PaletteIndexLines[MAX_FRAMEBUFFER_HEIGHT];
bool Graphics::PaletteUpdated = false;
bool Graphics::PaletteIndexLinesUpdated = false;

Texture* Graphics::PaletteTexture = NULL;
Texture* Graphics::PaletteIndexTexture = NULL;
Uint32* Graphics::PaletteIndexTextureData = NULL;

Texture* Graphics::CurrentRenderTarget = NULL;
Sint32 Graphics::CurrentScene3D = -1;
Sint32 Graphics::CurrentVertexBuffer = -1;

Shader* Graphics::CurrentShader = NULL;
Shader* Graphics::PostProcessShader = NULL;
bool Graphics::UsingPostProcessShader = false;

bool Graphics::SmoothFill = false;
bool Graphics::SmoothStroke = false;

float Graphics::PixelOffset = 0.0f;
bool Graphics::UsePalettes = false;
bool Graphics::UsePaletteIndexLines = false;
bool Graphics::UseTinting = false;
bool Graphics::UseDepthTesting = false;
bool Graphics::UseSoftwareRenderer = false;
bool Graphics::UseIntegerRotation = false;

unsigned Graphics::CurrentFrame = 0;

GraphicsFunctions Graphics::Internal;
GraphicsFunctions* Graphics::GfxFunctions = &Graphics::Internal;
const char* Graphics::Renderer = "default";

void Graphics::Init() {
	Graphics::TextureMap = new HashMap<Texture*>(NULL, 32);

	for (size_t i = 0; i < MATRIX_STACK_SIZE; i++) {
		Matrix4x4::Identity(&Graphics::ViewMatrixStack[i]);
		Matrix4x4::Identity(&Graphics::ModelMatrixStack[i]);
	}
	Graphics::ViewMatrix = &Graphics::ViewMatrixStack[0];
	Graphics::ModelMatrix = &Graphics::ModelMatrixStack[0];
	Graphics::MatrixStackID = 1;

	Graphics::CurrentClip.Enabled = false;
	Graphics::BackupClip.Enabled = false;

	Graphics::Reset();

	int w, h;
	SDL_GetWindowSize(Application::Window, &w, &h);

	Viewport* vp = &Graphics::CurrentViewport;
	vp->X = vp->Y = 0.0f;
	vp->Width = w;
	vp->Height = h;
	Graphics::BackupViewport = Graphics::CurrentViewport;

	Graphics::GfxFunctions->Init();

	Log::Print(Log::LOG_VERBOSE, "Window Size: %d x %d", w, h);
	Log::Print(Log::LOG_INFO,
		"Window Pixel Format: %s",
		SDL_GetPixelFormatName(SDL_GetWindowPixelFormat(Application::Window)));
	Log::Print(Log::LOG_INFO, "VSync: %s", Graphics::VsyncEnabled ? "true" : "false");
	if (Graphics::MultisamplingEnabled) {
		Log::Print(Log::LOG_VERBOSE, "Multisample: %d", Graphics::MultisamplingEnabled);
	}
	else {
		Log::Print(Log::LOG_VERBOSE, "Multisample: false");
	}
	Log::Print(Log::LOG_VERBOSE,
		"Max Texture Size: %d x %d",
		Graphics::MaxTextureWidth,
		Graphics::MaxTextureHeight);

	InitCapabilities();

	Graphics::Initialized = true;
}
void Graphics::InitCapabilities() {
	Application::AddCapability("graphics_shaders", Graphics::SupportsShaders);
	Application::AddCapability("graphics_textureFormat", (int)Graphics::TextureFormat);
	Application::AddCapability("gpu_maxTextureWidth", (int)Graphics::MaxTextureWidth);
	Application::AddCapability("gpu_maxTextureHeight", (int)Graphics::MaxTextureHeight);
	Application::AddCapability("gpu_maxTextureUnits", (int)Graphics::MaxTextureUnits);
}
void Graphics::ChooseBackend() {
	SoftwareRenderer::SetGraphicsFunctions();

	// Set renderers
	Graphics::Renderer = NULL;

#ifdef DEVELOPER_MODE
	char renderer[64];
	if (Application::Settings->GetString("dev", "renderer", renderer, sizeof renderer)) {
#ifdef USING_OPENGL
		if (!strcmp(renderer, "opengl")) {
			Graphics::Renderer = "opengl";
			GLRenderer::SetGraphicsFunctions();
			return;
		}
#endif
#ifdef USING_DIRECT3D
		if (!strcmp(renderer, "direct3d")) {
			Graphics::Renderer = "direct3d";
			D3DRenderer::SetGraphicsFunctions();
			return;
		}
#endif
		if (!strcmp(renderer, "sdl2")) {
			Graphics::Renderer = "sdl2";
			SDL2Renderer::SetGraphicsFunctions();
			return;
		}
		if (!Graphics::Renderer) {
			Log::Print(Log::LOG_WARN,
				"Could not find renderer \"%s\" on this platform!",
				renderer);
		}
	}
#endif

// Compiler-directed renderer
#ifdef USING_DIRECT3D
	if (!Graphics::Renderer) {
		Graphics::Renderer = "direct3d";
		D3DRenderer::SetGraphicsFunctions();
	}
#endif
#ifdef USING_OPENGL
	if (!Graphics::Renderer) {
		Graphics::Renderer = "opengl";
		GLRenderer::SetGraphicsFunctions();
	}
#endif
#ifdef USING_METAL
	if (!Graphics::Renderer) {
		Graphics::Renderer = "metal";
		MetalRenderer::SetGraphicsFunctions();
	}
#endif

	if (!Graphics::Renderer) {
		Graphics::Renderer = "sdl2";
		SDL2Renderer::SetGraphicsFunctions();
	}
}
Uint32 Graphics::GetWindowFlags() {
	return Graphics::GfxFunctions->GetWindowFlags();
}
void Graphics::SetVSync(bool enabled) {
	Graphics::GfxFunctions->SetVSync(enabled);
}
void Graphics::Reset() {
	if (Graphics::Initialized) {
		Graphics::UseSoftwareRenderer = false;
		Graphics::UsePalettes = false;
		Graphics::UsePaletteIndexLines = false;
		Graphics::UseIntegerRotation = false;
	}

	Graphics::BlendColors[0] = Graphics::BlendColors[1] = Graphics::BlendColors[2] =
		Graphics::BlendColors[3] = 1.0;

	Graphics::TintColors[0] = Graphics::TintColors[1] = Graphics::TintColors[2] =
		Graphics::TintColors[3] = 1.0;

	for (int p = 0; p < MAX_PALETTE_COUNT; p++) {
		for (int c = 0; c < 0x100; c++) {
			Graphics::PaletteColors[p][c] = 0xFF000000U;
			Graphics::PaletteColors[p][c] |= (c & 0x07) << 5; // Red?
			Graphics::PaletteColors[p][c] |= (c & 0x18) << 11; // Green?
			Graphics::PaletteColors[p][c] |= (c & 0xE0) << 16; // Blue?
		}
	}
	memset(Graphics::PaletteIndexLines, 0, sizeof(Graphics::PaletteIndexLines));
	Graphics::PaletteUpdated = Graphics::PaletteIndexLinesUpdated = true;

	Graphics::StencilEnabled = false;
	Graphics::StencilTest = StencilTest_Always;
	Graphics::StencilOpPass = StencilOp_Keep;
	Graphics::StencilOpFail = StencilOp_Keep;

	SetDotPattern(0);
	SetDotPatternOffsetX(0);
	SetDotPatternOffsetY(0);
}
void Graphics::Dispose() {
	Graphics::UnloadData();

	for (Texture *texture = Graphics::TextureHead, *next; texture != NULL; texture = next) {
		next = texture->Next;
		Graphics::DisposeTexture(texture);
	}
	Graphics::TextureHead = NULL;
	Graphics::PaletteTexture = NULL;
	Graphics::PaletteIndexTexture = NULL;
	Graphics::FramebufferTexture = NULL;

	if (Graphics::PaletteIndexTextureData != NULL) {
		Memory::Free(Graphics::PaletteIndexTextureData);
		Graphics::PaletteIndexTextureData = NULL;
	}

	if (Graphics::GfxFunctions->Dispose != nullptr) {
		Graphics::GfxFunctions->Dispose();
	}

	delete Graphics::TextureMap;
}
void Graphics::UnloadData() {
	Graphics::UnloadSceneData();

	Graphics::DeleteShaders();
	Graphics::DeleteVertexBuffers();

	for (Uint32 i = 0; i < MAX_3D_SCENES; i++) {
		Graphics::DeleteScene3D(i);
	}

	Graphics::DeleteSpriteSheetMap();
}
void Graphics::DeleteShaders() {
	Graphics::CurrentShader = nullptr;
	Graphics::PostProcessShader = nullptr;

	for (int i = 0; i < MAX_SCENE_VIEWS; i++) {
		Scene::Views[i].CurrentShader = nullptr;
	}

	for (Uint32 i = 0; i < Graphics::Shaders.size(); i++) {
		delete Shaders[i];
	}

	Graphics::Shaders.clear();
}
void Graphics::DeleteVertexBuffers() {
	for (Uint32 i = 0; i < Graphics::VertexBuffers.size(); i++) {
		Graphics::DeleteVertexBuffer(i);
	}
	Graphics::VertexBuffers.clear();
}

Point Graphics::ProjectToScreen(float x, float y, float z) {
	Point p;
	float vec4[4];
	Matrix4x4* matrix;

	matrix = &Graphics::ViewMatrixStack[MatrixStackID - 1];

	vec4[0] = x;
	vec4[1] = y;
	vec4[2] = z;
	vec4[3] = 1.0f;
	Matrix4x4::Multiply(matrix, &vec4[0]);

	p.X = (vec4[0] + 1.0f) / 2.0f * Graphics::CurrentViewport.Width;
	p.Y = (vec4[1] - 1.0f) / -2.0f * Graphics::CurrentViewport.Height;
	p.Z = vec4[2];
	return p;
}

Texture* Graphics::CreateTexture(int format, int access, Uint32 width, Uint32 height) {
	Texture* texture = Graphics::GfxFunctions->CreateTexture(format, access, width, height);
	if (!texture) {
		return NULL;
	}

	texture->Next = Graphics::TextureHead;
	if (Graphics::TextureHead) {
		Graphics::TextureHead->Prev = texture;
	}

	Graphics::TextureHead = texture;

	return texture;
}
Texture* Graphics::CreateTextureFromPixels(int format,
	Uint32 width,
	Uint32 height,
	void* pixels,
	int pitch) {
	Texture* texture = Graphics::CreateTexture(format, TextureAccess_STATIC, width, height);
	if (texture) {
		Graphics::UpdateTexture(texture, NULL, pixels, pitch);
	}

	return texture;
}
bool Graphics::ReinitializeTexture(Texture* texture,
	int format,
	int access,
	Uint32 width,
	Uint32 height) {
	if (Graphics::GfxFunctions == &SoftwareRenderer::BackendFunctions) {
		return Texture::Reinitialize(texture, format, access, width, height);
	}
	else if (Graphics::GfxFunctions->ReinitializeTexture) {
		return Graphics::GfxFunctions->ReinitializeTexture(
			texture, format, access, width, height);
	}

	return false;
}
int Graphics::LockTexture(Texture* texture, void** pixels, int* pitch) {
	if (Graphics::GfxFunctions == &SoftwareRenderer::BackendFunctions) {
		return 1;
	}
	return Graphics::GfxFunctions->LockTexture(texture, pixels, pitch);
}
int Graphics::UpdateTexture(Texture* texture, SDL_Rect* src, void* pixels, int pitch) {
	if (texture->Pixels != pixels) {
		memcpy(texture->Pixels, pixels, pitch * texture->Height);
	}

	if (texture->DriverPixelData || texture->Format != texture->DriverFormat) {
		Uint32 inputPixelsX = 0;
		Uint32 inputPixelsY = 0;
		Uint32 inputPixelsW = texture->Width;
		Uint32 inputPixelsH = texture->Height;
		if (src) {
			inputPixelsX = src->x;
			inputPixelsY = src->y;
			inputPixelsW = src->w;
			inputPixelsH = src->h;
		}

		size_t bpp = Texture::GetFormatBytesPerPixel(texture->DriverFormat);

		if (texture->DriverPixelData == nullptr) {
			texture->DriverPixelData =
				Memory::TrackedCalloc("Graphics::UpdateTexture.texture.DriverPixelData", texture->Width * texture->Height, bpp);
		}

		Texture::Convert(pixels,
			texture->Format,
			texture->Pitch,
			0,
			0,
			texture->DriverPixelData,
			texture->DriverFormat,
			texture->Width * bpp,
			inputPixelsX,
			inputPixelsY,
			inputPixelsW,
			inputPixelsH);

		pixels = texture->DriverPixelData;
	}

	int result = Graphics::GfxFunctions->UpdateTexture(texture, src, pixels, pitch);

	if (!texture->KeepDriverPixelsResident()) {
		Memory::Free(texture->DriverPixelData);
		texture->DriverPixelData = nullptr;
	}

	return result;
}
int Graphics::UpdateYUVTexture(Texture* texture,
	SDL_Rect* src,
	Uint8* pixelsY,
	int pitchY,
	Uint8* pixelsU,
	int pitchU,
	Uint8* pixelsV,
	int pitchV) {
	if (!Graphics::GfxFunctions->UpdateYUVTexture) {
		return 0;
	}
	if (Graphics::GfxFunctions == &SoftwareRenderer::BackendFunctions) {
		return 1;
	}
	return Graphics::GfxFunctions->UpdateYUVTexture(
		texture, src, pixelsY, pitchY, pixelsU, pitchU, pixelsV, pitchV);
}
void Graphics::CopyTexturePixels(Texture* dest,
	int destX,
	int destY,
	Texture* src,
	int srcX,
	int srcY,
	int srcWidth,
	int srcHeight) {
	if (Graphics::GfxFunctions->CopyTexturePixels) {
		Graphics::GfxFunctions->CopyTexturePixels(
			dest, destX, destY, src, srcX, srcY, srcWidth, srcHeight);
	}
	else {
		dest->CopyPixels(src, srcX, srcY, srcWidth, srcHeight, destX, destY);
	}
}
bool Graphics::ResizeTexture(Texture* texture, Uint32 width, Uint32 height) {
	return Graphics::ReinitializeTexture(
		texture, texture->Format, texture->Access, width, height);
}
int Graphics::SetTexturePalette(Texture* texture, void* palette, unsigned numPaletteColors) {
	texture->SetPalette((Uint32*)palette, numPaletteColors);
	if (Graphics::GfxFunctions == &SoftwareRenderer::BackendFunctions ||
		!Graphics::GfxFunctions->SetTexturePalette) {
		return 1;
	}
	return Graphics::GfxFunctions->SetTexturePalette(texture, palette, numPaletteColors);
}
bool Graphics::ConvertTextureToFormat(Texture* texture,
	int destFormat,
	Uint32* palColors,
	unsigned numPaletteColors,
	unsigned transparentPixel) {
	if (texture->Format == destFormat) {
		return true;
	}

	void* pixels = nullptr;

	if (destFormat == TextureFormat_INDEXED) {
		pixels = Texture::GetPalettizedPixels(texture->Pixels,
			texture->Format,
			texture->Width,
			texture->Height,
			palColors,
			numPaletteColors,
			transparentPixel);
		if (!pixels) {
			return false;
		}
	}
	else if (texture->Format == TextureFormat_INDEXED) {
		pixels = Texture::GetNonIndexedPixels(texture->Pixels,
			texture->Width,
			texture->Height,
			destFormat,
			palColors,
			numPaletteColors);
		if (!pixels) {
			return false;
		}
	}
	else {
		int destBytesPerPixel = Texture::GetFormatBytesPerPixel(destFormat);

		pixels = Memory::TrackedMalloc("Graphics::ConvertTextureToFormat.pixels", texture->Width * texture->Height * destBytesPerPixel);
		if (!pixels) {
			return false;
		}

		Texture::Convert(texture->Pixels,
			texture->Format,
			texture->Pitch,
			0,
			0,
			pixels,
			destFormat,
			texture->Width * destBytesPerPixel,
			0,
			0,
			texture->Width,
			texture->Height);
	}

	if (!ReinitializeTexture(
		    texture, destFormat, texture->Access, texture->Width, texture->Height)) {
		Memory::Free(pixels);

		return false;
	}

	UpdateTexture(texture, NULL, pixels, texture->Pitch);

	if (destFormat == TextureFormat_INDEXED) {
		Uint32* palette = (Uint32*)Memory::TrackedMalloc("Graphics::ConvertTextureFormat.palette", numPaletteColors * sizeof(Uint32));
		memcpy(palette, palColors, numPaletteColors * sizeof(Uint32));
		texture->SetPalette(palette, numPaletteColors);
	}

	Memory::Free(pixels);

	return true;
}
void Graphics::SetTextureMinFilter(Texture* texture, int filterMode) {
	if (texture && Graphics::GfxFunctions->SetTextureMinFilter) {
		Graphics::GfxFunctions->SetTextureMinFilter(texture, filterMode);
	}
}
void Graphics::SetTextureMagFilter(Texture* texture, int filterMode) {
	if (texture && Graphics::GfxFunctions->SetTextureMagFilter) {
		Graphics::GfxFunctions->SetTextureMagFilter(texture, filterMode);
	}
}
void Graphics::UnlockTexture(Texture* texture) {
	Graphics::GfxFunctions->UnlockTexture(texture);
}
void Graphics::DisposeTexture(Texture* texture) {
	if (texture == nullptr) {
		return;
	}

	Graphics::GfxFunctions->DisposeTexture(texture);

	if (texture->Next) {
		texture->Next->Prev = texture->Prev;
	}

	if (texture->Prev) {
		texture->Prev->Next = texture->Next;
	}
	else {
		Graphics::TextureHead = texture->Next;
	}

	texture->Dispose();

	Memory::Free(texture);
}
TextureReference* Graphics::GetSpriteSheet(string sheetPath) {
	if (Graphics::SpriteSheetTextureMap.count(sheetPath) != 0) {
		TextureReference* textureRef = Graphics::SpriteSheetTextureMap.at(sheetPath);
		textureRef->AddRef();
		return textureRef;
	}

	return nullptr;
}
TextureReference* Graphics::AddSpriteSheet(string sheetPath, Texture* texture) {
	TextureReference* ref = Graphics::GetSpriteSheet(sheetPath);
	if (ref == nullptr) {
		ref = new TextureReference(texture);
		Graphics::SpriteSheetTextureMap[sheetPath] = ref;
	}
	return ref;
}
void Graphics::DisposeSpriteSheet(string sheetPath) {
	if (Graphics::SpriteSheetTextureMap.count(sheetPath) != 0) {
		TextureReference* textureRef = Graphics::SpriteSheetTextureMap.at(sheetPath);
		if (textureRef->TakeRef()) {
			Graphics::DisposeTexture(textureRef->TexturePtr);
			Graphics::SpriteSheetTextureMap.erase(sheetPath);
			delete textureRef;
		}
	}
}
void Graphics::DeleteSpriteSheetMap() {
	for (std::map<std::string, TextureReference*>::iterator it =
			Graphics::SpriteSheetTextureMap.begin();
		it != Graphics::SpriteSheetTextureMap.end();
		it++) {
		Graphics::DisposeTexture(it->second->TexturePtr);
		delete it->second;
	}

	Graphics::SpriteSheetTextureMap.clear();
}

Uint32 Graphics::CreateVertexBuffer(Uint32 maxVertices, int unloadPolicy) {
	Uint32 idx = 0xFFFFFFFF;

	for (Uint32 i = 0; i < Graphics::VertexBuffers.size(); i++) {
		if (Graphics::VertexBuffers[i] == NULL) {
			idx = i;
			break;
		}
	}

	VertexBuffer* vtxbuf;
	if (Graphics::Internal.CreateVertexBuffer) {
		vtxbuf = (VertexBuffer*)Graphics::Internal.CreateVertexBuffer(maxVertices);
	}
	else {
		vtxbuf = new VertexBuffer(maxVertices);
	}

	vtxbuf->UnloadPolicy = unloadPolicy;

	if (idx == 0xFFFFFFFF) {
		size_t sz = Graphics::VertexBuffers.size();
		if (sz < MAX_VERTEX_BUFFERS) {
			Graphics::VertexBuffers.push_back(vtxbuf);
			idx = sz;
		}
	}
	else {
		Graphics::VertexBuffers[idx] = vtxbuf;
	}

	return idx;
}
void Graphics::DeleteVertexBuffer(Uint32 vertexBufferIndex) {
	if (vertexBufferIndex >= Graphics::VertexBuffers.size()) {
		return;
	}
	if (!Graphics::VertexBuffers[vertexBufferIndex]) {
		return;
	}

	if (Graphics::Internal.DeleteVertexBuffer) {
		Graphics::Internal.DeleteVertexBuffer(Graphics::VertexBuffers[vertexBufferIndex]);
	}
	else {
		delete Graphics::VertexBuffers[vertexBufferIndex];
	}
	Graphics::VertexBuffers[vertexBufferIndex] = NULL;
}

Shader* Graphics::CreateShader() {
	if (!Graphics::GfxFunctions->CreateShader) {
		return nullptr;
	}

	Shader* shader = Graphics::GfxFunctions->CreateShader();
	if (shader == nullptr) {
		return nullptr;
	}

	Shaders.push_back(shader);

	return shader;
}
void Graphics::DeleteShader(Shader* shader) {
	auto it = std::find(Shaders.begin(), Shaders.end(), shader);
	if (it != Shaders.end()) {
		delete shader;

		Shaders.erase(it);
	}
}
void Graphics::SetUserShader(Shader* shader) {
	if (!Graphics::GfxFunctions->SetUserShader) {
		return;
	}

	try {
		Graphics::CurrentShader = shader;
		Graphics::GfxFunctions->SetUserShader(shader);
	} catch (const std::runtime_error& error) {
		Graphics::CurrentShader = nullptr;
		throw error;
	}
}

void Graphics::SetFilter(int filter) {
	if (Graphics::GfxFunctions->SetFilter) {
		Graphics::GfxFunctions->SetFilter(filter);
	}
}

void Graphics::SetTextureInterpolation(bool interpolate) {
	Graphics::TextureInterpolate = interpolate;
}

void Graphics::Clear() {
	Graphics::GfxFunctions->Clear();
}
void Graphics::Present() {
	Graphics::GfxFunctions->Present();
	Graphics::CurrentFrame++;
}

void Graphics::SoftwareStart(int viewIndex) {
	Graphics::GfxFunctions = &SoftwareRenderer::BackendFunctions;
	SoftwareRenderer::RenderStart(viewIndex);
}
void Graphics::SoftwareEnd(int viewIndex) {
	SoftwareRenderer::RenderEnd(viewIndex);
	Graphics::GfxFunctions = &Graphics::Internal;
	Graphics::UpdateTexture(Graphics::CurrentRenderTarget,
		NULL,
		Graphics::CurrentRenderTarget->Pixels,
		Graphics::CurrentRenderTarget->Pitch);
}

void Graphics::UpdateGlobalPalette() {
	if (Graphics::PaletteTexture == nullptr) {
		Graphics::PaletteTexture = CreateTexture(Graphics::TextureFormat,
			TextureAccess_STREAMING,
			PALETTE_ROW_SIZE,
			MAX_PALETTE_COUNT);

		if (Graphics::PaletteTexture == nullptr) {
			return;
		}
	}

	Graphics::UpdateTexture(Graphics::PaletteTexture,
		nullptr,
		(Uint32*)Graphics::PaletteColors,
		Graphics::PaletteTexture->Pitch);

	if (Graphics::GfxFunctions->UpdateGlobalPalette) {
		Graphics::GfxFunctions->UpdateGlobalPalette(Graphics::PaletteTexture);
	}
}
void Graphics::UpdatePaletteIndexTable() {
	if (Graphics::PaletteIndexTexture == nullptr) {
		Graphics::PaletteIndexTexture = CreateTexture(TextureFormat_RGBA8888,
			TextureAccess_STREAMING,
			PALETTE_INDEX_TEXTURE_SIZE,
			PALETTE_INDEX_TEXTURE_SIZE);

		if (Graphics::PaletteIndexTexture == nullptr) {
			return;
		}
	}

	if (Graphics::PaletteIndexTextureData == nullptr) {
		Graphics::PaletteIndexTextureData = (Uint32*)Memory::TrackedCalloc("Graphics::PaletteIndexTextureData",
			PALETTE_INDEX_TEXTURE_SIZE * PALETTE_INDEX_TEXTURE_SIZE, sizeof(Uint32));
	}

	for (size_t i = 0; i < MAX_FRAMEBUFFER_HEIGHT; i++) {
		Graphics::PaletteIndexTextureData[i] = 0xFF000000 | PaletteIndexLines[i];
	}

	Graphics::UpdateTexture(Graphics::PaletteIndexTexture,
		nullptr,
		Graphics::PaletteIndexTextureData,
		Graphics::PaletteIndexTexture->Pitch);

	if (Graphics::GfxFunctions->UpdatePaletteIndexTable) {
		Graphics::GfxFunctions->UpdatePaletteIndexTable(Graphics::PaletteIndexTexture);
	}
}
int Graphics::GetPaletteTransparentColor(Uint32* palColors, unsigned numPaletteColors) {
	for (unsigned i = 0; i < numPaletteColors; i++) {
		Uint8 alpha =
			ColorUtils::GetAlphaChannel(palColors[i], Graphics::PreferredPixelFormat);
		if (alpha == 0) {
			return (int)i;
		}
	}

	return -1;
}

void Graphics::UnloadSceneData() {
	for (Uint32 i = 0; i < Graphics::VertexBuffers.size(); i++) {
		VertexBuffer* buffer = Graphics::VertexBuffers[i];
		if (!buffer || buffer->UnloadPolicy > SCOPE_SCENE) {
			continue;
		}

		Graphics::DeleteVertexBuffer(i);
	}

	for (Uint32 i = 0; i < MAX_3D_SCENES; i++) {
		Scene3D* scene = &Graphics::Scene3Ds[i];
		if (!scene->Initialized || scene->UnloadPolicy > SCOPE_SCENE) {
			continue;
		}

		Graphics::DeleteScene3D(i);
	}
}

bool Graphics::SetRenderTarget(Texture* texture) {
	if (texture && !Graphics::CurrentRenderTarget) {
		Graphics::BackupViewport = Graphics::CurrentViewport;
		Graphics::BackupClip = Graphics::CurrentClip;
	}

	if (!Graphics::GfxFunctions->SetRenderTarget(texture)) {
		return false;
	}

	Graphics::CurrentRenderTarget = texture;

	Viewport* vp = &Graphics::CurrentViewport;
	if (texture) {
		vp->X = 0.0;
		vp->Y = 0.0;
		vp->Width = texture->Width;
		vp->Height = texture->Height;
	}
	else {
		Graphics::CurrentViewport = Graphics::BackupViewport;
		Graphics::CurrentClip = Graphics::BackupClip;
	}

	Graphics::GfxFunctions->UpdateViewport();
	Graphics::GfxFunctions->UpdateClipRect();

	return true;
}
bool Graphics::CreateFramebufferTexture() {
	int maxWidth, maxHeight;
	GetScreenSize(maxWidth, maxHeight);

	bool createTexture = FramebufferTexture == nullptr;

	if (!createTexture) {
		if (FramebufferWidth != maxWidth || FramebufferHeight != maxHeight) {
			DisposeTexture(FramebufferTexture);

			createTexture = true;
		}
	}

	if (createTexture) {
		FramebufferTexture = CreateTexture(
			Graphics::TextureFormat, TextureAccess_STREAMING, maxWidth, maxHeight);

		if (FramebufferTexture == nullptr) {
			return false;
		}

		FramebufferWidth = maxWidth;
		FramebufferHeight = maxHeight;
	}

	return true;
}
bool Graphics::UpdateFramebufferTexture() {
	if (!Graphics::GfxFunctions->ReadFramebuffer || !Graphics::GfxFunctions->UpdateTexture ||
		!Graphics::CreateFramebufferTexture()) {
		return false;
	}

	Graphics::GfxFunctions->ReadFramebuffer(Graphics::FramebufferTexture->Pixels,
		0,
		0,
		Graphics::FramebufferTexture->Width,
		Graphics::FramebufferTexture->Height);
	Graphics::GfxFunctions->UpdateTexture(Graphics::FramebufferTexture,
		nullptr,
		(Uint32*)Graphics::FramebufferTexture->Pixels,
		Graphics::FramebufferTexture->Pitch);

	return true;
}
void Graphics::SetPostProcessShader(Shader* shader) {
	PostProcessShader = shader;
	UsingPostProcessShader = shader != nullptr;
}
void Graphics::DoScreenPostProcess() {
	if (!UsingPostProcessShader) {
		return;
	}

	if (!Graphics::UpdateFramebufferTexture()) {
		return;
	}

	int ww, wh;
	SDL_GetWindowSize(Application::Window, &ww, &wh);
	Graphics::SetViewport(0.0, 0.0, ww, wh);
	Graphics::UpdateOrthoFlipped(ww, wh);
	Graphics::SetDepthTesting(false);
	Graphics::SetBlendMode(BlendMode_NORMAL);
	Graphics::SetBlendColor(1.0, 1.0, 1.0, 1.0);
	Graphics::TextureBlend = false;

	Graphics::SetUserShader(Graphics::PostProcessShader);
	Graphics::DrawTexture(Graphics::FramebufferTexture,
		0.0,
		0.0,
		Graphics::FramebufferTexture->Width,
		Graphics::FramebufferTexture->Height,
		0.0,
		0.0,
		ww,
		wh);
	Graphics::SetUserShader(nullptr);
}
void Graphics::CopyFramebuffer(int sourceX,
	int sourceY,
	int sourceW,
	int sourceH,
	int destX,
	int destY,
	int destW,
	int destH,
	Texture* texture) {
	if (!Graphics::GfxFunctions->ReadFramebuffer) {
		return;
	}

	if (texture == nullptr) {
		return;
	}

	int maxWidth, maxHeight;
	Graphics::GetScreenSize(maxWidth, maxHeight);

	if (sourceX < 0) {
		sourceX = 0;
	}
	if (sourceY < 0) {
		sourceY = 0;
	}
	if (sourceW < 0 || sourceW > maxWidth) {
		sourceW = maxWidth;
	}
	if (sourceH < 0 || sourceH > maxHeight) {
		sourceH = maxHeight;
	}
	if (sourceX >= sourceW || sourceY >= sourceH) {
		return;
	}
	if (sourceW <= 0 || sourceH <= 0) {
		return;
	}

	if (destX < 0) {
		destX = 0;
	}
	if (destY < 0) {
		destY = 0;
	}
	if (destW > (int)texture->Width) {
		destW = texture->Width;
	}
	if (destH > (int)texture->Height) {
		destH = texture->Height;
	}
	if (destX >= destW || destY >= sourceH) {
		return;
	}
	if (destW <= 0 || destH <= 0) {
		return;
	}

	if (sourceX == 0 && sourceY == 0 && destX == 0 && destY == 0 && destW == sourceW &&
		destH == sourceH) {
		Graphics::GfxFunctions->ReadFramebuffer(texture->Pixels, 0, 0, destW, destH);
		return;
	}

	if (!Graphics::CreateFramebufferTexture()) {
		return;
	}

	Graphics::GfxFunctions->ReadFramebuffer(
		FramebufferTexture->Pixels, sourceX, sourceY, sourceW, sourceH);

	Texture::ScaleInto(FramebufferTexture, 0, 0, sourceW, sourceH, texture);
}
void Graphics::CopyScreen(int sourceX,
	int sourceY,
	int sourceW,
	int sourceH,
	int destX,
	int destY,
	int destW,
	int destH,
	Texture* texture) {
	if (!texture) {
		return;
	}

	GraphicsFunctions* lastGfxFunctions = Graphics::GfxFunctions;
	Graphics::GfxFunctions = &Graphics::Internal;

	// Changing the render target also changes the projection matrix
	Matrix4x4 lastProjectionMatrix = *Scene::Views[Scene::ViewCurrent].ProjectionMatrix;

	Texture* lastRenderTarget = Graphics::CurrentRenderTarget;
	if (lastRenderTarget && !Graphics::SetRenderTarget(nullptr)) {
		Graphics::GfxFunctions = lastGfxFunctions;
		return;
	}

	CopyFramebuffer(sourceX, sourceY, sourceW, sourceH, destX, destY, destW, destH, texture);

	if (lastRenderTarget) {
		Graphics::SetRenderTarget(lastRenderTarget);
		Matrix4x4::Copy(Scene::Views[Scene::ViewCurrent].ProjectionMatrix, &lastProjectionMatrix);
	}

	Graphics::GfxFunctions = lastGfxFunctions;
}
void Graphics::UpdateOrtho(float width, float height) {
	Graphics::GfxFunctions->UpdateOrtho(0.0f, 0.0f, width, height);
}
void Graphics::UpdateOrthoFlipped(float width, float height) {
	Graphics::GfxFunctions->UpdateOrtho(0.0f, height, width, 0.0f);
}
void Graphics::UpdatePerspective(float fovy, float aspect, float nearv, float farv) {
	Graphics::GfxFunctions->UpdatePerspective(fovy, aspect, nearv, farv);
}
void Graphics::UpdateProjectionMatrix() {
	Graphics::GfxFunctions->UpdateProjectionMatrix();
}
void Graphics::MakePerspectiveMatrix(Matrix4x4* out,
	float fov,
	float near,
	float far,
	float aspect) {
	Graphics::GfxFunctions->MakePerspectiveMatrix(out, fov, near, far, aspect);
}
void Graphics::CalculateMVPMatrix(Matrix4x4* output,
	Matrix4x4* modelMatrix,
	Matrix4x4* viewMatrix,
	Matrix4x4* projMatrix) {
	if (viewMatrix && projMatrix) {
		Matrix4x4 modelView;

		if (modelMatrix) {
			Matrix4x4::Multiply(&modelView, modelMatrix, viewMatrix);
			Matrix4x4::Multiply(output, &modelView, projMatrix);
		}
		else {
			Matrix4x4::Multiply(output, viewMatrix, projMatrix);
		}
	}
	else if (modelMatrix) {
		*output = *modelMatrix;
	}
	else {
		Matrix4x4::Identity(output);
	}
}
void Graphics::GetScreenSize(int& outWidth, int& outHeight) {
	if (Graphics::CurrentRenderTarget) {
		outWidth = Graphics::CurrentRenderTarget->Width;
		outHeight = Graphics::CurrentRenderTarget->Height;
	}
	else {
		int w, h;
		SDL_GetWindowSize(Application::Window, &w, &h);
		outWidth = w;
		outHeight = h;
	}
}
void Graphics::SetViewport(float x, float y, float w, float h) {
	Viewport* vp = &Graphics::CurrentViewport;
	if (x < 0) {
		int screenW, screenH;
		vp->X = 0.0;
		vp->Y = 0.0;
		Graphics::GetScreenSize(screenW, screenH);
		vp->Width = screenW;
		vp->Height = screenH;
	}
	else {
		vp->X = x;
		vp->Y = y;
		vp->Width = w;
		vp->Height = h;
	}
	Graphics::GfxFunctions->UpdateViewport();
}
void Graphics::ResetViewport() {
	Graphics::SetViewport(-1.0, 0.0, 0.0, 0.0);
}
void Graphics::Resize(int width, int height) {
	Graphics::GfxFunctions->UpdateWindowSize(width, height);
}

void Graphics::SetClip(int x, int y, int width, int height) {
	Graphics::CurrentClip.Enabled = true;
	Graphics::CurrentClip.X = x;
	Graphics::CurrentClip.Y = y;
	Graphics::CurrentClip.Width = width;
	Graphics::CurrentClip.Height = height;
	Graphics::GfxFunctions->UpdateClipRect();
}
void Graphics::ClearClip() {
	Graphics::CurrentClip.Enabled = false;
	Graphics::GfxFunctions->UpdateClipRect();
}

Matrix4x4* SaveMatrix(Matrix4x4* matrixStack, size_t pos) {
	Matrix4x4* top = &matrixStack[pos - 1];
	Matrix4x4* push = &matrixStack[pos];
	Matrix4x4::Copy(push, top);
	return push;
}
void Graphics::Save() {
	if (MatrixStackID >= MATRIX_STACK_SIZE) {
		Error::Fatal("Draw.Save stack too big!");
	}

	ViewMatrix = SaveMatrix(ViewMatrixStack, MatrixStackID);
	ModelMatrix = SaveMatrix(ModelMatrixStack, MatrixStackID);
	MatrixStackID++;
}
void Graphics::Translate(float x, float y, float z) {
	Matrix4x4::Translate(ModelMatrix, ModelMatrix, x, y, z);
}
void Graphics::Rotate(float x, float y, float z) {
	Matrix4x4::Rotate(ModelMatrix, ModelMatrix, x, 1.0, 0.0, 0.0);
	Matrix4x4::Rotate(ModelMatrix, ModelMatrix, y, 0.0, 1.0, 0.0);
	Matrix4x4::Rotate(ModelMatrix, ModelMatrix, z, 0.0, 0.0, 1.0);
}
void Graphics::Scale(float x, float y, float z) {
	Matrix4x4::Scale(ModelMatrix, ModelMatrix, x, y, z);
}
void Graphics::Restore() {
	if (MatrixStackID == 1) {
		return;
	}
	MatrixStackID--;
	ViewMatrix = &ViewMatrixStack[MatrixStackID - 1];
	ModelMatrix = &ModelMatrixStack[MatrixStackID - 1];
}

BlendState Graphics::GetBlendState() {
	BlendState state;
	state.Opacity = (int)(Graphics::BlendColors[3] * 0xFF);
	state.Mode = Graphics::BlendMode;
	state.Tint.Enabled = Graphics::UseTinting;
	state.Tint.Color = ColorUtils::ToRGB(Graphics::TintColors);
	state.Tint.Amount = (int)(Graphics::TintColors[3] * 0xFF);
	state.Tint.Mode = Graphics::TintMode;
	state.FilterMode = 0;
	return state;
}

void Graphics::PushState() {
	if (StateStack.size() == 256) {
		Error::Fatal("Graphics::PushState stack too big!");
	}

	GraphicsState state;

	state.CurrentShader = (void*)Graphics::CurrentShader;
	state.CurrentViewport = Graphics::CurrentViewport;
	state.CurrentClip = Graphics::CurrentClip;
	state.BlendMode = Graphics::BlendMode;
	state.TintMode = Graphics::TintMode;
	state.TextureBlend = Graphics::TextureBlend;
	state.UsePalettes = Graphics::UsePalettes;
	state.UsePaletteIndexLines = Graphics::UsePaletteIndexLines;
	state.UseTinting = Graphics::UseTinting;
	state.UseDepthTesting = Graphics::UseDepthTesting;

	memcpy(state.BlendColors, Graphics::BlendColors, sizeof(Graphics::BlendColors));
	memcpy(state.TintColors, Graphics::TintColors, sizeof(Graphics::TintColors));

	StateStack.push(state);

	Graphics::Save();
}
void Graphics::PopState() {
	if (StateStack.size() == 0) {
		return;
	}

	GraphicsState state = StateStack.top();

	Graphics::SetUserShader((Shader*)state.CurrentShader);

	Graphics::SetBlendMode(state.BlendMode);
	Graphics::SetBlendColor(state.BlendColors[0],
		state.BlendColors[1],
		state.BlendColors[2],
		state.BlendColors[3]);

	Graphics::SetTintEnabled(state.UseTinting);
	Graphics::SetTintMode(state.TintMode);
	Graphics::SetTintColor(
		state.TintColors[0], state.TintColors[1], state.TintColors[2], state.TintColors[3]);

	Graphics::CurrentViewport = state.CurrentViewport;
	Graphics::CurrentClip = state.CurrentClip;
	Graphics::TextureBlend = state.TextureBlend;
	Graphics::UsePalettes = state.UsePalettes;
	Graphics::UsePaletteIndexLines = state.UsePaletteIndexLines;
	Graphics::UseDepthTesting = state.UseDepthTesting;

	Graphics::SetDepthTesting(Graphics::UseDepthTesting);

	if (Graphics::GfxFunctions->UpdateViewport) {
		Graphics::GfxFunctions->UpdateViewport();
	}
	if (Graphics::GfxFunctions->UpdateClipRect) {
		Graphics::GfxFunctions->UpdateClipRect();
	}

	StateStack.pop();

	Graphics::Restore();
}

void Graphics::SetBlendColor(float r, float g, float b, float a) {
	Graphics::BlendColors[0] = Math::Clamp(r, 0.0f, 1.0f);
	Graphics::BlendColors[1] = Math::Clamp(g, 0.0f, 1.0f);
	Graphics::BlendColors[2] = Math::Clamp(b, 0.0f, 1.0f);
	Graphics::BlendColors[3] = Math::Clamp(a, 0.0f, 1.0f);

	if (Graphics::GfxFunctions->SetBlendColor) {
		Graphics::GfxFunctions->SetBlendColor(r, g, b, a);
	}
}
void Graphics::SetBlendMode(int blendMode) {
	Graphics::BlendMode = blendMode;
	switch (blendMode) {
	case BlendMode_NORMAL:
		Graphics::SetBlendMode(BlendFactor_SRC_ALPHA,
			BlendFactor_INV_SRC_ALPHA,
			BlendFactor_ONE,
			BlendFactor_INV_SRC_ALPHA);
		break;
	case BlendMode_ADD:
		Graphics::SetBlendMode(BlendFactor_SRC_ALPHA,
			BlendFactor_ONE,
			BlendFactor_SRC_ALPHA,
			BlendFactor_ONE);
		break;
	case BlendMode_MAX:
		Graphics::SetBlendMode(BlendFactor_SRC_ALPHA,
			BlendFactor_INV_SRC_COLOR,
			BlendFactor_SRC_ALPHA,
			BlendFactor_INV_SRC_COLOR);
		break;
	case BlendMode_SUBTRACT:
		Graphics::SetBlendMode(BlendFactor_ZERO,
			BlendFactor_INV_SRC_COLOR,
			BlendFactor_SRC_ALPHA,
			BlendFactor_INV_SRC_ALPHA);
		break;
	default:
		Graphics::SetBlendMode(BlendFactor_SRC_ALPHA,
			BlendFactor_INV_SRC_ALPHA,
			BlendFactor_SRC_ALPHA,
			BlendFactor_INV_SRC_ALPHA);
	}
}

void Graphics::SetBlendEquation(int equ) {
	if (Graphics::GfxFunctions->SetBlendEquation) {
		Graphics::GfxFunctions->SetBlendEquation(equ);
	}
}

void Graphics::SetBlendMode(int srcC, int dstC, int srcA, int dstA) {
	if (Graphics::GfxFunctions->SetBlendMode) {
		Graphics::GfxFunctions->SetBlendMode(srcC, dstC, srcA, dstA);
	}
}
void Graphics::SetTintColor(float r, float g, float b, float a) {
	Graphics::TintColors[0] = Math::Clamp(r, 0.0f, 1.0f);
	Graphics::TintColors[1] = Math::Clamp(g, 0.0f, 1.0f);
	Graphics::TintColors[2] = Math::Clamp(b, 0.0f, 1.0f);
	Graphics::TintColors[3] = Math::Clamp(a, 0.0f, 1.0f);

	if (Graphics::GfxFunctions->SetTintColor) {
		Graphics::GfxFunctions->SetTintColor(r, g, b, a);
	}
}
void Graphics::SetTintMode(int mode) {
	Graphics::TintMode = mode;

	if (Graphics::GfxFunctions->SetTintMode) {
		Graphics::GfxFunctions->SetTintMode(mode);
	}
}
void Graphics::SetTintEnabled(bool enabled) {
	Graphics::UseTinting = enabled;

	if (Graphics::GfxFunctions->SetTintEnabled) {
		Graphics::GfxFunctions->SetTintEnabled(enabled);
	}
}
void Graphics::SetLineWidth(float n) {
	if (Graphics::GfxFunctions->SetLineWidth) {
		Graphics::GfxFunctions->SetLineWidth(n);
	}
}

void Graphics::StrokeLine(float x1, float y1, float x2, float y2) {
	if (Graphics::GfxFunctions->StrokeLine) {
		Graphics::GfxFunctions->StrokeLine(x1, y1, x2, y2);
	}
}
void Graphics::StrokeCircle(float x, float y, float rad, float thickness) {
	if (Graphics::GfxFunctions->StrokeCircle) {
		Graphics::GfxFunctions->StrokeCircle(x, y, rad, thickness);
	}
}
void Graphics::StrokeEllipse(float x, float y, float w, float h) {
	if (Graphics::GfxFunctions->StrokeEllipse) {
		Graphics::GfxFunctions->StrokeEllipse(x, y, w, h);
	}
}
void Graphics::StrokeTriangle(float x1, float y1, float x2, float y2, float x3, float y3) {
	if (Graphics::GfxFunctions->StrokeLine) {
		Graphics::GfxFunctions->StrokeLine(x1, y1, x2, y2);
		Graphics::GfxFunctions->StrokeLine(x2, y2, x3, y3);
		Graphics::GfxFunctions->StrokeLine(x3, y3, x1, y1);
	}
}
void Graphics::StrokeRectangle(float x, float y, float w, float h) {
	if (Graphics::GfxFunctions->StrokeRectangle) {
		Graphics::GfxFunctions->StrokeRectangle(x, y, w, h);
	}
}
void Graphics::FillCircle(float x, float y, float rad) {
	if (Graphics::GfxFunctions->FillCircle) {
		Graphics::GfxFunctions->FillCircle(x, y, rad);
	}
}
void Graphics::FillEllipse(float x, float y, float w, float h) {
	if (Graphics::GfxFunctions->FillEllipse) {
		Graphics::GfxFunctions->FillEllipse(x, y, w, h);
	}
}
void Graphics::FillRectangle(float x, float y, float w, float h) {
	if (Graphics::GfxFunctions->FillRectangle) {
		Graphics::GfxFunctions->FillRectangle(x, y, w, h);
	}
}
void Graphics::FillTriangle(float x1, float y1, float x2, float y2, float x3, float y3) {
	if (Graphics::GfxFunctions->FillTriangle) {
		Graphics::GfxFunctions->FillTriangle(x1, y1, x2, y2, x3, y3);
	}
}
void Graphics::FillTriangleBlend(float* xc, float* yc, int* colors) {
	if (Graphics::GfxFunctions->FillTriangleBlend) {
		Graphics::GfxFunctions->FillTriangleBlend(xc, yc, colors);
	}
}
void Graphics::FillQuad(float* xc, float* yc) {
	if (Graphics::GfxFunctions->FillQuad) {
		Graphics::GfxFunctions->FillQuad(xc, yc);
	}
}
void Graphics::FillQuadBlend(float* xc, float* yc, int* colors) {
	if (Graphics::GfxFunctions->FillQuadBlend) {
		Graphics::GfxFunctions->FillQuadBlend(xc, yc, colors);
	}
}
void Graphics::DrawTriangle(Texture* texture,
	float* xc,
	float* yc,
	float* tu,
	float* tv,
	int* colors) {
	if (Graphics::GfxFunctions->DrawTriangle) {
		Graphics::GfxFunctions->DrawTriangle(texture, xc, yc, tu, tv, colors);
	}
}
void Graphics::DrawQuad(Texture* texture, float* xc, float* yc, float* tu, float* tv, int* colors) {
	if (Graphics::GfxFunctions->DrawQuad) {
		Graphics::GfxFunctions->DrawQuad(texture, xc, yc, tu, tv, colors);
	}
}

void Graphics::DrawTexture(Texture* texture,
	float sx,
	float sy,
	float sw,
	float sh,
	float x,
	float y,
	float w,
	float h,
	int paletteID) {
	if (Graphics::GfxFunctions->DrawTexture) {
		if (Graphics::UsePaletteIndexLines) {
			paletteID = PALETTE_INDEX_TABLE_ID;
		}

		Graphics::GfxFunctions->DrawTexture(texture, sx, sy, sw, sh, x, y, w, h, paletteID);
	}
}
void Graphics::DrawSprite(ISprite* sprite,
	int animation,
	int frame,
	float x,
	float y,
	bool flipX,
	bool flipY,
	float scaleW,
	float scaleH,
	float rotation,
	int paletteID) {
	if (Graphics::GfxFunctions->DrawSprite) {
		if (Graphics::UsePaletteIndexLines) {
			paletteID = PALETTE_INDEX_TABLE_ID;
		}

		Graphics::GfxFunctions->DrawSprite(
			sprite, animation, frame, x, y, flipX, flipY, scaleW, scaleH, rotation, paletteID);
	}
}
void Graphics::DrawSpritePart(ISprite* sprite,
	int animation,
	int frame,
	int sx,
	int sy,
	int sw,
	int sh,
	float x,
	float y,
	bool flipX,
	bool flipY,
	float scaleW,
	float scaleH,
	float rotation,
	int paletteID) {
	if (Graphics::GfxFunctions->DrawSpritePart) {
		if (Graphics::UsePaletteIndexLines) {
			paletteID = PALETTE_INDEX_TABLE_ID;
		}

		Graphics::GfxFunctions->DrawSpritePart(sprite,
			animation,
			frame,
			sx,
			sy,
			sw,
			sh,
			x,
			y,
			flipX,
			flipY,
			scaleW,
			scaleH,
			rotation,
			paletteID);
	}
}
void Graphics::DrawTexture(Texture* texture,
	float sx,
	float sy,
	float sw,
	float sh,
	float x,
	float y,
	float w,
	float h) {
	if (Graphics::GfxFunctions->DrawTexture) {
		int paletteID = Graphics::UsePaletteIndexLines ? PALETTE_INDEX_TABLE_ID : 0;
		Graphics::GfxFunctions->DrawTexture(texture, sx, sy, sw, sh, x, y, w, h, paletteID);
	}
}
void Graphics::DrawSprite(ISprite* sprite,
	int animation,
	int frame,
	float x,
	float y,
	bool flipX,
	bool flipY,
	float scaleW,
	float scaleH,
	float rotation) {
	int paletteID = Graphics::UsePaletteIndexLines ? PALETTE_INDEX_TABLE_ID : 0;
	Graphics::DrawSprite(
		sprite, animation, frame, x, y, flipX, flipY, scaleW, scaleH, rotation, paletteID);
}
void Graphics::DrawSpritePart(ISprite* sprite,
	int animation,
	int frame,
	int sx,
	int sy,
	int sw,
	int sh,
	float x,
	float y,
	bool flipX,
	bool flipY,
	float scaleW,
	float scaleH,
	float rotation) {
	int paletteID = Graphics::UsePaletteIndexLines ? PALETTE_INDEX_TABLE_ID : 0;
	Graphics::DrawSpritePart(sprite,
		animation,
		frame,
		sx,
		sy,
		sw,
		sh,
		x,
		y,
		flipX,
		flipY,
		scaleW,
		scaleH,
		rotation,
		paletteID);
}

std::vector<Uint32> Graphics::GetTextCodepoints(Font* font, const char* text) {
	std::vector<Uint32> codepoints = StringUtils::GetCodepoints(text);

	std::vector<Uint32> output;
	output.reserve(codepoints.size());

	for (size_t i = 0; i < codepoints.size(); i++) {
		Uint32 codepoint = codepoints[i];
		if (codepoint != (Uint32)-1 && ((char)codepoint == '\n' || (char)codepoint == ' ' ||
			(font->IsValidCodepoint(codepoint) && font->RequestGlyph(codepoint)))) {
			output.push_back(codepoint);
		}
	}

	return output;
}

void Graphics::DrawGlyph(Font* font,
	Uint32 codepoint,
	float x,
	float y,
	float scale,
	float glyphScale,
	float ascent,
	int paletteID) {
	// For performance, this doesn't check if font or font->Sprite are nullptr.
	// Also, RequestGlyph must have been called before for this codepoint.
	FontGlyph& glyph = font->Glyphs[codepoint];

	float glyphX = x + (glyph.OffsetX * glyphScale);
	float glyphY = y + (glyph.OffsetY * glyphScale);

	glyphY += ascent * scale;

	Graphics::DrawSprite(font->Sprite,
		0,
		glyph.FrameID,
		glyphX,
		glyphY,
		false,
		false,
		glyphScale,
		glyphScale,
		0.0f,
		paletteID);
}

void Graphics::DrawEllipsis(Font* font,
	float x,
	float y,
	float scale,
	float glyphScale,
	float ascent,
	int paletteID) {
	if (font->HasGlyph(ELLIPSIS_CODE_POINT) && font->RequestGlyph(ELLIPSIS_CODE_POINT)) {
		DrawGlyph(font, ELLIPSIS_CODE_POINT, x, y, scale, glyphScale, ascent);
	}
	else if (font->HasGlyph(FULL_STOP_CODE_POINT) && font->RequestGlyph(FULL_STOP_CODE_POINT)) {
		float currX = x;

		for (size_t i = 0; i < 3; i++) {
			DrawGlyph(font, 0x002E, currX, y, scale, glyphScale, ascent, paletteID);

			currX += font->Glyphs[FULL_STOP_CODE_POINT].Advance * scale;
		}
	}
}

void Graphics::DrawEllipsisLegacy(ISprite* sprite,
	float x,
	float y,
	float advance,
	float baseline,
	int paletteID) {
	int glyph = '.';

	advance = sprite->Animations[0].Frames[glyph].Advance * advance;

	for (size_t i = 0; i < 3; i++) {
		Graphics::DrawSprite(sprite,
			0,
			glyph,
			std::floor(x),
			std::floor(y - sprite->Animations[0].AnimationSpeed * baseline),
			false,
			false,
			1.0f,
			1.0f,
			0.0f,
			paletteID);

		x += advance;
	}
}

void Graphics::DrawText(Font* font,
	const char* text,
	float x,
	float y,
	TextDrawParams* params,
	int paletteID) {
	// Obtain codepoints and check if the font needs to be updated
	std::vector<Uint32> codepoints = GetTextCodepoints(font, text);

	size_t numCodepoints = codepoints.size();
	if (numCodepoints == 0) {
		return;
	}

	font->Update();

	if (font->Sprite == nullptr || font->Sprite->Spritesheets.size() == 0) {
		return;
	}

	// Draw the codepoints
	float currX = x;
	float currY = y;

	float ascent = params->Ascent;
	float descent = params->Descent;
	float leading = params->Leading;

	float scale = params->FontSize / font->Size;
	float xyScale = scale / font->Oversampling;

	bool texBlend = Graphics::TextureBlend;
	Graphics::TextureBlend = true;

	for (size_t i = 0; i < numCodepoints; i++) {
		Uint32 codepoint = codepoints[i];
		if (codepoint == '\n') {
			currX = x;
			currY += (ascent - descent + leading) * scale;
			continue;
		}
		else if (codepoint == ' ') {
			currX += font->SpaceWidth * scale;
			continue;
		}

		FontGlyph& glyph = font->Glyphs[codepoint];

		DrawGlyph(font, codepoint, currX, currY, scale, xyScale, ascent, paletteID);

		currX += glyph.Advance * scale;
	}

	Graphics::TextureBlend = texBlend;
}
void Graphics::DrawTextWrapped(Font* font,
	const char* text,
	float x,
	float y,
	TextDrawParams* params,
	int paletteID) {
	// Obtain codepoints and check if the font needs to be updated
	std::vector<Uint32> codepoints = GetTextCodepoints(font, text);

	size_t numCodepoints = codepoints.size();
	if (numCodepoints == 0) {
		return;
	}

	font->Update();

	if (font->Sprite == nullptr || font->Sprite->Spritesheets.size() == 0) {
		return;
	}

	// Draw the codepoints
	float currX = x;
	float currY = y;

	float ascent = params->Ascent;
	float descent = params->Descent;
	float leading = params->Leading;

	float scale = params->FontSize / font->Size;
	float xyScale = scale / font->Oversampling;

	bool texBlend = Graphics::TextureBlend;
	Graphics::TextureBlend = true;

	int word = 0;
	int lineNo = 1;

	Uint32* codepointsData = codepoints.data();
	Uint32* linestart = codepointsData;
	Uint32* wordstart = codepointsData;
	Uint32* codepointsEnd = codepointsData + numCodepoints;

	float ellipsisWidth = 0.0;

	bool drawEllipsis = params->Flags & TEXTDRAW_ELLIPSIS;
	if (drawEllipsis) {
		// Load correct ellipsis glyph
		if (font->HasGlyph(ELLIPSIS_CODE_POINT)) {
			drawEllipsis = font->RequestGlyph(ELLIPSIS_CODE_POINT);
		}
		else if (font->HasGlyph(FULL_STOP_CODE_POINT)) {
			drawEllipsis = font->RequestGlyph(FULL_STOP_CODE_POINT);
		}
		else {
			drawEllipsis = false;
		}

		if (drawEllipsis) {
			ellipsisWidth = font->GetEllipsisWidth() * scale;
		}
	}

	for (size_t i = 0; i < numCodepoints; i++) {
		Uint32* codepointsPtr = (codepointsData + i);
		Uint32 codepoint = *codepointsPtr;

		bool isLineBreak = codepoint == 0x000A;

		if ((codepointsPtr != wordstart && codepoint == 0x0020) || isLineBreak) {
			bool canLineBreak = isLineBreak;
			if (!canLineBreak && word > 0) {
				float lineWidth = 0.0f;

				for (Uint32* o = linestart; o < codepointsPtr; o++) {
					float advance = (*o == 0x0020) ? font->SpaceWidth
								       : font->Glyphs[*o].Advance;
					lineWidth += advance * scale;
				}

				canLineBreak = lineWidth > params->MaxWidth;
			}

			Uint32* start = isLineBreak ? (codepointsPtr + 1) : wordstart;
			Uint32* end = isLineBreak ? codepointsPtr : (wordstart - 1);

			if (canLineBreak) {
				bool isLastLine =
					params->MaxLines > 0 && lineNo == params->MaxLines;

				currX = x;

				for (Uint32* o = linestart; o < end; o++) {
					float advance = (*o == 0x0020) ? font->SpaceWidth
								       : font->Glyphs[*o].Advance;

					advance *= scale;

					// Draw ellipsis if the text no longer fits
					if (isLastLine && drawEllipsis &&
						(currX - x) + advance >
							params->MaxWidth - ellipsisWidth) {
						Graphics::DrawEllipsis(font,
							currX,
							currY,
							scale,
							xyScale,
							ascent,
							paletteID);
						Graphics::TextureBlend = texBlend;
						return;
					}

					if (*o != 0x0020) {
						DrawGlyph(font,
							*o,
							currX,
							currY,
							scale,
							xyScale,
							ascent,
							paletteID);
					}

					currX += advance;
				}

				if (isLastLine) {
					// Draw ellipsis if the text no longer fits AND there is still space
					if (drawEllipsis &&
						(currX - x) < params->MaxWidth - ellipsisWidth) {
						Graphics::DrawEllipsis(font,
							currX,
							currY,
							scale,
							xyScale,
							ascent,
							paletteID);
					}

					Graphics::TextureBlend = texBlend;
					return;
				}

				lineNo++;
				linestart = start;

				currY += (ascent - descent + leading) * scale;
			}

			wordstart = codepointsPtr + 1;
			word++;
		}
	}

	// Draw the remaining line
	currX = x;

	for (Uint32* o = linestart; o < codepointsEnd; o++) {
		float advance = (*o == 0x0020) ? font->SpaceWidth : font->Glyphs[*o].Advance;

		advance *= scale;

		// Draw ellipsis if the text no longer fits
		if (drawEllipsis && (currX - x) + advance > params->MaxWidth - ellipsisWidth) {
			Graphics::DrawEllipsis(
				font, currX, currY, scale, xyScale, ascent, paletteID);
			break;
		}

		if (*o != 0x0020 && *o != 0x000A) {
			DrawGlyph(font, *o, currX, currY, scale, xyScale, ascent, paletteID);
		}

		currX += advance;
	}

	Graphics::TextureBlend = texBlend;
}
void Graphics::DrawTextEllipsis(Font* font,
	const char* text,
	float x,
	float y,
	TextDrawParams* params,
	int paletteID) {
	TextDrawParams localParams = *params;

	localParams.Flags |= TEXTDRAW_ELLIPSIS;

	DrawTextWrapped(font, text, x, y, &localParams, paletteID);
}

// StandardLibrary calls this.
void Graphics::DrawGlyph(Font* font,
	Uint32 codepoint,
	float x,
	float y,
	TextDrawParams* params,
	int paletteID) {
	if (!(font->IsValidCodepoint(codepoint) && font->RequestGlyph(codepoint))) {
		return;
	}

	font->Update();

	if (font->Sprite == nullptr || font->Sprite->Spritesheets.size() == 0) {
		return;
	}

	float ascent = params->Ascent;
	float scale = params->FontSize / font->Size;
	float xyScale = scale / font->Oversampling;

	bool texBlend = Graphics::TextureBlend;
	Graphics::TextureBlend = true;

	DrawGlyph(font, codepoint, x, y, scale, xyScale, ascent, paletteID);

	Graphics::TextureBlend = texBlend;
}

void Graphics::MeasureText(Font* font,
	const char* text,
	TextDrawParams* params,
	float& maxW,
	float& maxH) {
	// Obtain codepoints and check if the font needs to be updated
	std::vector<Uint32> codepoints = GetTextCodepoints(font, text);

	size_t numCodepoints = codepoints.size();
	if (numCodepoints == 0) {
		return;
	}

	font->Update();

	float currX = 0.0f;
	float currY = 0.0f;

	float ascent = params->Ascent;
	float descent = params->Descent;
	float leading = params->Leading;

	float scale = params->FontSize / font->Size;
	float xyScale = scale / font->Oversampling;

	for (size_t i = 0; i < numCodepoints; i++) {
		float glyphY = 0.0f;

		Uint32 codepoint = codepoints[i];
		if (codepoint == '\n') {
			currX = 0.0f;
			currY += (ascent - descent + leading) * scale;
		}
		else if (codepoint == ' ') {
			currX += font->SpaceWidth * scale;
		}
		else {
			FontGlyph& glyph = font->Glyphs[codepoint];

			currX += glyph.Advance * scale;
			glyphY += (ascent * scale) + (glyph.OffsetY * xyScale) +
				(glyph.Height * xyScale);
		}

		if (currX > maxW) {
			maxW = currX;
		}
		if (currY + glyphY > maxH) {
			maxH = currY + glyphY;
		}
	}
}
void Graphics::MeasureTextWrapped(Font* font,
	const char* text,
	TextDrawParams* params,
	float& maxW,
	float& maxH) {
	// Obtain codepoints and check if the font needs to be updated
	std::vector<Uint32> codepoints = GetTextCodepoints(font, text);

	size_t numCodepoints = codepoints.size();
	if (numCodepoints == 0) {
		return;
	}

	font->Update();

	float currX = 0.0f;
	float currY = 0.0f;

	float ascent = params->Ascent;
	float descent = params->Descent;
	float leading = params->Leading;

	float scale = params->FontSize / font->Size;
	float xyScale = scale / font->Oversampling;

	int word = 0;
	int lineNo = 1;

	Uint32* codepointsData = codepoints.data();
	Uint32* linestart = codepointsData;
	Uint32* wordstart = codepointsData;
	Uint32* codepointsEnd = codepointsData + numCodepoints;

	for (size_t i = 0; i < numCodepoints; i++) {
		Uint32* codepointsPtr = (codepointsData + i);
		Uint32 codepoint = *codepointsPtr;

		bool isLineBreak = codepoint == 0x000A;

		if ((codepointsPtr != wordstart && codepoint == 0x0020) || isLineBreak) {
			bool canLineBreak = isLineBreak;
			if (!canLineBreak && word > 0) {
				float lineWidth = 0.0f;

				for (Uint32* o = linestart; o < codepointsPtr; o++) {
					float advance = (*o == 0x0020) ? font->SpaceWidth
								       : font->Glyphs[*o].Advance;
					lineWidth += advance * scale;
				}

				canLineBreak = lineWidth > params->MaxWidth;
			}

			Uint32* start = isLineBreak ? (codepointsPtr + 1) : wordstart;
			Uint32* end = isLineBreak ? codepointsPtr : (wordstart - 1);

			if (canLineBreak) {
				currX = 0.0f;

				for (Uint32* o = linestart; o < end; o++) {
					float glyphY = 0.0f;

					if (*o == 0x0020) {
						currX += font->SpaceWidth * scale;
					}
					else {
						FontGlyph& glyph = font->Glyphs[*o];

						currX += glyph.Advance * scale;
						glyphY += (ascent * scale) +
							(glyph.OffsetY * xyScale) +
							(glyph.Height * xyScale);
					}

					if (currX > maxW) {
						maxW = currX;
					}
					if (currY + glyphY > maxH) {
						maxH = currY + glyphY;
					}
				}

				if (params->MaxLines > 0 && lineNo == params->MaxLines) {
					return;
				}

				lineNo++;
				linestart = start;

				currY += (ascent - descent + leading) * scale;
			}

			wordstart = codepointsPtr + 1;
			word++;
		}
	}

	// Measure the remaining line
	currX = 0.0f;

	for (Uint32* o = linestart; o < codepointsEnd; o++) {
		float glyphY = 0.0f;

		if (*o == 0x0020) {
			currX += font->SpaceWidth * scale;
		}
		else {
			FontGlyph& glyph = font->Glyphs[*o];

			currX += glyph.Advance * scale;
			glyphY += (ascent * scale) + (glyph.OffsetY * xyScale) +
				(glyph.Height * xyScale);
		}

		if (currX > maxW) {
			maxW = currX;
		}
		if (currY + glyphY > maxH) {
			maxH = currY + glyphY;
		}
	}
}

// Those are the old text drawing functions. They do not handle UTF-8!
// Eventually, the Font class will be able to handle bitmap fonts as well.
int _Text_GetLetter(int l) {
	if (l < 0) {
		return ' ';
	}
	return l;
}

void Graphics::DrawTextLegacy(ISprite* sprite,
	const char* text,
	float basex,
	float basey,
	LegacyTextDrawParams* params,
	int paletteID) {
	float x = basex;
	float y = basey;
	float* lineWidths;
	int line = 0;
	char l;

	// Count lines
	for (const char* i = text; *i; i++) {
		if (*i == '\n') {
			line++;
			continue;
		}
	}
	line++;
	lineWidths = (float*)Memory::TrackedMalloc("Graphics::DrawTextLegacy.lineWidths", line * sizeof(float));
	if (!lineWidths) {
		return;
	}

	// Get line widths
	line = 0;
	x = 0.0f;
	for (const char* i = text; *i; i++) {
		l = _Text_GetLetter((Uint8)*i);
		if (l == '\n') {
			lineWidths[line++] = x;
			x = 0.0f;
			continue;
		}
		x += sprite->Animations[0].Frames[l].Advance * params->Advance;
	}
	lineWidths[line++] = x;

	// Draw text
	line = 0;
	x = basex;
	bool lineBack = true;
	for (const char* i = text; *i; i++) {
		l = _Text_GetLetter((Uint8)*i);
		if (lineBack) {
			x -= sprite->Animations[0].Frames[l].OffsetX;
			lineBack = false;
		}

		if (l == '\n') {
			x = basex;
			y += sprite->Animations[0].FrameToLoop * params->Ascent;
			lineBack = true;
			line++;
			continue;
		}

		Graphics::DrawSprite(sprite,
			0,
			l,
			std::floor(x - lineWidths[line] * params->Align),
			std::floor(y - sprite->Animations[0].AnimationSpeed * params->Baseline),
			false,
			false,
			1.0f,
			1.0f,
			0.0f,
			paletteID);
		x += sprite->Animations[0].Frames[l].Advance * params->Advance;
	}

	Memory::Free(lineWidths);
}
void Graphics::DrawTextWrappedLegacy(ISprite* sprite,
	const char* text,
	float basex,
	float basey,
	LegacyTextDrawParams* params,
	int paletteID) {
	float x = basex;
	float y = basey;

	// Draw text
	int word = 0;
	const char* linestart = text;
	const char* wordstart = text;
	bool lineBack = true;
	int lineNo = 1;
	char l, lm;

	bool drawEllipsis = params->Flags & TEXTDRAW_ELLIPSIS;
	float ellipsisWidth = 0.0;
	if (drawEllipsis) {
		ellipsisWidth = sprite->Animations[0].Frames['.'].Advance * 3;
	}

	for (const char* i = text;; i++) {
		l = _Text_GetLetter((Uint8)*i);
		if (((l == ' ' || l == 0) && i != wordstart) || l == '\n') {
			float testWidth = 0.0f;
			for (const char* o = linestart; o < i; o++) {
				lm = _Text_GetLetter((Uint8)*o);
				testWidth +=
					sprite->Animations[0].Frames[lm].Advance * params->Advance;
			}

			if ((testWidth > params->MaxWidth && word > 0) || l == '\n') {
				bool isLastLine =
					params->MaxLines > 0 && lineNo == params->MaxLines;

				float lineWidth = 0.0f;
				for (const char* o = linestart; o < wordstart - 1; o++) {
					lm = _Text_GetLetter((Uint8)*o);
					if (lineBack) {
						lineWidth -=
							sprite->Animations[0].Frames[lm].OffsetX;
						lineBack = false;
					}
					lineWidth += sprite->Animations[0].Frames[lm].Advance *
						params->Advance;
				}
				lineBack = true;

				float startx = basex - lineWidth * params->Align;

				x = startx;
				for (const char* o = linestart; o < wordstart - 1; o++) {
					lm = _Text_GetLetter((Uint8)*o);
					if (lineBack) {
						x -= sprite->Animations[0].Frames[lm].OffsetX;
						lineBack = false;
					}

					float advance = sprite->Animations[0].Frames[lm].Advance *
						params->Advance;

					// Draw ellipsis if the text no longer fits
					if (isLastLine && drawEllipsis &&
						(x - startx) + advance >
							params->MaxWidth - ellipsisWidth) {
						Graphics::DrawEllipsisLegacy(sprite,
							x,
							y,
							params->Advance,
							params->Baseline,
							paletteID);
						return;
					}

					Graphics::DrawSprite(sprite,
						0,
						lm,
						std::floor(x),
						std::floor(y - sprite->Animations[0].AnimationSpeed * params->Baseline),
						false,
						false,
						1.0f,
						1.0f,
						0.0f,
						paletteID);
					x += advance;
				}

				if (isLastLine) {
					// Draw ellipsis if the text no longer fits AND there is still space
					if (drawEllipsis &&
						(x - startx) < params->MaxWidth - ellipsisWidth) {
						Graphics::DrawEllipsisLegacy(sprite,
							x,
							y,
							params->Advance,
							params->Baseline,
							paletteID);
					}
					return;
				}

				lineNo++;

				linestart = wordstart;
				y += sprite->Animations[0].FrameToLoop * params->Ascent;
				lineBack = true;
			}

			wordstart = i + 1;
			word++;
		}
		if (!l) {
			break;
		}
	}

	float lineWidth = 0.0f;
	for (const char* o = linestart; *o; o++) {
		l = _Text_GetLetter((Uint8)*o);
		if (lineBack) {
			lineWidth -= sprite->Animations[0].Frames[l].OffsetX;
			lineBack = false;
		}
		lineWidth += sprite->Animations[0].Frames[l].Advance * params->Advance;
	}
	lineBack = true;

	// Draw the remaining line
	float startx = basex - lineWidth * params->Align;
	x = startx;
	for (const char* o = linestart; *o; o++) {
		l = _Text_GetLetter((Uint8)*o);
		if (lineBack) {
			x -= sprite->Animations[0].Frames[l].OffsetX;
			lineBack = false;
		}

		float advance = sprite->Animations[0].Frames[l].Advance * params->Advance;

		// Draw ellipsis if the text no longer fits
		if (drawEllipsis && (x - startx) + advance > params->MaxWidth - ellipsisWidth) {
			Graphics::DrawEllipsisLegacy(
				sprite, x, y, params->Advance, params->Baseline, paletteID);
			return;
		}

		Graphics::DrawSprite(sprite,
			0,
			l,
			std::floor(x),
			std::floor(y - sprite->Animations[0].AnimationSpeed * params->Baseline),
			false,
			false,
			1.0f,
			1.0f,
			0.0f,
			paletteID);
		x += advance;
	}
}
void Graphics::DrawTextEllipsisLegacy(ISprite* sprite,
	const char* text,
	float basex,
	float basey,
	LegacyTextDrawParams* params,
	int paletteID) {
	LegacyTextDrawParams localParams = *params;

	localParams.Flags |= TEXTDRAW_ELLIPSIS;

	DrawTextWrappedLegacy(sprite, text, basex, basey, &localParams, paletteID);
}

void Graphics::DrawGlyphLegacy(ISprite* sprite,
	Uint32 codepoint,
	float basex,
	float basey,
	LegacyTextDrawParams* params,
	int paletteID) {
	char l = _Text_GetLetter((Uint8)codepoint);
	float charWidth = sprite->Animations[0].Frames[l].Advance * params->Advance;
	basex -= sprite->Animations[0].Frames[l].OffsetX;

	Graphics::DrawSprite(sprite,
		0,
		l,
		basex - charWidth * params->Align,
		basey - sprite->Animations[0].AnimationSpeed * params->Baseline,
		false,
		false,
		1.0f,
		1.0f,
		0.0f,
		paletteID);
}

void Graphics::MeasureTextLegacy(ISprite* sprite,
	const char* text,
	LegacyTextDrawParams* params,
	float& maxW,
	float& maxH) {
	float x = 0.0, y = 0.0;
	float lineHeight = sprite->Animations[0].FrameToLoop;

	maxW = maxH = 0.0;

	for (const char* i = text; *i; i++) {
		if (*i == '\n') {
			x = 0.0;
			y += lineHeight * params->Ascent;
		}
		else {
			x += sprite->Animations[0].Frames[*i].Advance * params->Advance;

			if (maxW < x) {
				maxW = x;
			}
		}

		if (maxH < y +
				(sprite->Animations[0].Frames[*i].Height -
					sprite->Animations[0].Frames[*i].OffsetY)) {
			maxH = y +
				(sprite->Animations[0].Frames[*i].Height -
					sprite->Animations[0].Frames[*i].OffsetY);
		}
	}
}
void Graphics::MeasureTextWrappedLegacy(ISprite* sprite,
	const char* text,
	LegacyTextDrawParams* params,
	float& maxW,
	float& maxH) {
	int word = 0;
	const char* linestart = text;
	const char* wordstart = text;

	float x = 0.0, y = 0.0;
	float lineHeight = sprite->Animations[0].FrameToLoop;

	maxW = maxH = 0.0;

	int lineNo = 1;
	for (const char* i = text;; i++) {
		if (((*i == ' ' || *i == 0) && i != wordstart) || *i == '\n') {
			float lineWidth = 0.0f;
			for (const char* o = linestart; o < i; o++) {
				lineWidth +=
					sprite->Animations[0].Frames[*o].Advance * params->Advance;
			}
			if ((lineWidth > params->MaxWidth && word > 0) || *i == '\n') {
				x = 0.0f;
				for (const char* o = linestart; o < wordstart - 1; o++) {
					x += sprite->Animations[0].Frames[*o].Advance *
						params->Advance;

					if (maxW < x) {
						maxW = x;
					}
					if (maxH < y +
							(sprite->Animations[0].Frames[*o].Height +
								sprite->Animations[0]
									.Frames[*o]
									.OffsetY)) {
						maxH = y +
							(sprite->Animations[0].Frames[*o].Height +
								sprite->Animations[0]
									.Frames[*o]
									.OffsetY);
					}
				}

				if (params->MaxLines > 0 && lineNo == params->MaxLines) {
					return;
				}
				lineNo++;

				linestart = wordstart;
				y += lineHeight * params->Ascent;
			}

			wordstart = i + 1;
			word++;
		}

		if (!*i) {
			break;
		}
	}

	x = 0.0f;
	for (const char* o = linestart; *o; o++) {
		x += sprite->Animations[0].Frames[*o].Advance * params->Advance;
		if (maxW < x) {
			maxW = x;
		}
		if (maxH < y +
				(sprite->Animations[0].Frames[*o].Height +
					sprite->Animations[0].Frames[*o].OffsetY)) {
			maxH = y +
				(sprite->Animations[0].Frames[*o].Height +
					sprite->Animations[0].Frames[*o].OffsetY);
		}
	}
}

Sint64 Graphics::CalcHorizontalParallaxPosition(TileLayer* layer,
	float viewX,
	float constant,
	float relative,
	float lineOffset) {
	Sint64 position = (Sint64)((Scene::Frame * constant) + (viewX * relative) + layer->OffsetX + lineOffset);

	if (layer->Flags & SceneLayer::FLAGS_REPEAT_X) {
		int layerWidth = layer->Width * Scene::TileWidth;

		position %= layerWidth;

		if (position < 0) {
			position += layerWidth;
		}
	}

	return position;
}
Sint64 Graphics::CalcVerticalParallaxPosition(TileLayer* layer,
	float viewY,
	float constant,
	float relative,
	float rowOffset) {
	Sint64 position = (Sint64)((Scene::Frame * constant) + (viewY * relative) + layer->OffsetY + rowOffset);

	if (layer->Flags & SceneLayer::FLAGS_REPEAT_Y) {
		int layerHeight = layer->Height * Scene::TileHeight;

		position %= layerHeight;

		if (position < 0) {
			position += layerHeight;
		}
	}

	return position;
}
void Graphics::CalcScanlineDeforms(TileLayer* layer,
	int start,
	int end,
	float viewX,
	int scrollLine,
	int* deformValues,
	int deformOffset,
	TileScanLine* scanLine) {
	int layerHeight = layer->Height * Scene::TileHeight;

	if (end > MAX_FRAMEBUFFER_HEIGHT) {
		end = MAX_FRAMEBUFFER_HEIGHT - 1;
	}

	int deformLine = scrollLine + deformOffset;
	// Iterate lines
	for (int i = start; i < end; i++, scrollLine++, deformLine++, scanLine++) {
		if (i < 0) {
			continue;
		}

		// If we've past the last line of the layer, return to the top
		if (scrollLine >= layerHeight) {
			scrollLine %= layerHeight;
		}

		// Set scanline start positions
		if (layer->ScrollInfoCount) {
			ScrollingInfo* info = &layer->ScrollInfos[layer->ScrollIndexes[scrollLine]];
			scanLine->SrcX = info->Position;
			if (info->CanDeform) {
				scanLine->SrcX += deformValues[deformLine & ((MAX_DEFORM_LINES >> 1) - 1)];
			}
		}
		else {
			scanLine->SrcX = Graphics::CalcHorizontalParallaxPosition(
				layer, viewX, layer->ConstantX, layer->RelativeX, 0.0f);
		}
		scanLine->SrcX <<= 16;
		scanLine->SrcY = scrollLine << 16;

		scanLine->DeltaX = 0x10000;
		scanLine->DeltaY = 0;
	}
}

void Graphics::DrawTileLayer_InitTileScanLines(TileLayer* layer, View* currentView) {
	float viewX = currentView->X;
	float viewY = currentView->Y;

	int layerHeight = layer->Height * Scene::TileHeight;
	int viewHeight = (int)std::ceil(currentView->GetScaledHeight());

	switch (layer->DrawBehavior) {
	case DrawBehavior_HorizontalParallax: {
		// Set parallax positions
		for (int i = 0; i < layer->ScrollInfoCount; i++) {
			ScrollingInfo* info = &layer->ScrollInfos[i];
			info->Position = Graphics::CalcHorizontalParallaxPosition(layer,
				viewX,
				layer->ConstantX + info->ConstantParallax,
				layer->RelativeX * info->RelativeParallax,
				info->Offset);
		}

		// Create scanlines
		int scrollLine = (int)((Scene::Frame * layer->ConstantY) +
			(viewY * layer->RelativeY) + layer->OffsetY);
		scrollLine %= layerHeight;
		if (scrollLine < 0) {
			scrollLine += layerHeight;
		}

		TileScanLine* scanLine = TileScanLineBuffer;

		// Calculate deform above the split line
		Graphics::CalcScanlineDeforms(layer,
			0,
			layer->DeformSplitLine,
			viewX,
			scrollLine,
			layer->DeformSetA,
			layer->DeformOffsetA,
			scanLine);

		// Calculate deform below the split line
		scrollLine += layer->DeformSplitLine;
		scanLine += layer->DeformSplitLine;
		Graphics::CalcScanlineDeforms(layer,
			layer->DeformSplitLine,
			viewHeight,
			viewX,
			scrollLine,
			layer->DeformSetB,
			layer->DeformOffsetB,
			scanLine);
		break;
	}
	case DrawBehavior_VerticalParallax: {
		int layerWidth = layer->Width * Scene::TileWidth;
		int viewWidth = (int)std::ceil(currentView->GetScaledWidth());
		if (viewWidth > MAX_FRAMEBUFFER_HEIGHT) {
			viewWidth = MAX_FRAMEBUFFER_HEIGHT;
		}

		for (int i = 0; i < layer->ScrollInfoCount; i++) {
			ScrollingInfo* info = &layer->ScrollInfos[i];
			info->Position = Graphics::CalcVerticalParallaxPosition(layer,
				viewY,
				layer->ConstantY + info->ConstantParallax,
				layer->RelativeY * info->RelativeParallax,
				info->Offset);
		}

		Sint64 scrollPos = (Sint64)((Scene::Frame * layer->ConstantY) + (viewX * layer->RelativeY) + layer->OffsetX) % layerWidth;
		if (scrollPos < 0) {
			scrollPos += layerWidth;
		}

		Sint64 defaultPosY = (Sint64)(viewY + layer->OffsetY) % layerHeight;
		if (defaultPosY < 0) {
			defaultPosY += layerHeight;
		}

		int scrollIndexCount;
		if (layer->WidthData > layer->HeightData) {
			scrollIndexCount = layer->WidthData * Scene::TileWidth;
		}
		else {
			scrollIndexCount = layer->HeightData * Scene::TileHeight;
		}

		TileScanLine* scanLine = TileScanLineBuffer;
		for (int i = 0; i < viewWidth; i++) {
			Sint64 srcY = defaultPosY;
			if (layer->ScrollInfoCount) {
				int index = 0;
				if (layer->UsingScrollIndexes && scrollPos < scrollIndexCount) {
					index = layer->ScrollIndexes[scrollPos];
				}
				if (index >= layer->ScrollInfoCount) {
					index = 0;
				}
				srcY = (Sint64)layer->ScrollInfos[index].Position;
			}

			scanLine->SrcX = scrollPos << 16;
			scanLine->SrcY = srcY << 16;
			scanLine->DeltaX = 0;
			scanLine->DeltaY = 0x10000;
			scanLine->Opacity = 0xFF;
			scanLine->MaxHorzCells = 0;
			scanLine->MaxVertCells = 0;

			if (++scrollPos == layerWidth) {
				scrollPos = 0;
			}
			scanLine++;
		}
		break;
	}
	case DrawBehavior_CustomTileScanLines: {
		Sint64 scrollPositionX = (Sint64)(currentView->X * layer->RelativeX);
		scrollPositionX += (Sint64)layer->OffsetX;
		scrollPositionX %= layer->Width * Scene::TileWidth;
		scrollPositionX <<= 16;

		float scrollOffset = Scene::Frame * layer->ConstantY;
		Sint64 scrollPositionY =
			(Sint64)(scrollOffset + (currentView->Y * layer->RelativeY));
		scrollPositionY += (Sint64)layer->OffsetY;
		scrollPositionY %= layerHeight;
		scrollPositionY <<= 16;

		TileScanLine* scanLine = TileScanLineBuffer;
		for (int i = 0; i < viewHeight; i++) {
			scanLine->SrcX = scrollPositionX;
			scanLine->SrcY = scrollPositionY;
			scanLine->DeltaX = 0x10000;
			scanLine->DeltaY = 0;

			scrollPositionY += 0x10000;
			scanLine++;
		}
		break;
	}
	}
}

void Graphics::DrawTile(TileSpriteInfo& info, int x, int y, bool flipX, bool flipY, bool usePaletteIndexLines) {
	if (!Graphics::GfxFunctions->DrawSprite) {
		return;
	}

	int paletteID;
	if (usePaletteIndexLines) {
		paletteID = PALETTE_INDEX_TABLE_ID;
	}
	else {
		paletteID = Scene::Tilesets[info.TilesetID].PaletteID;
	}

	Graphics::GfxFunctions->DrawSprite(info.Sprite,
		info.AnimationIndex,
		info.FrameIndex,
		x,
		y,
		flipX,
		flipY,
		1.0f,
		1.0f,
		0.0,
		(int)paletteID);
}
void Graphics::DrawTilePart(TileSpriteInfo& info,
	int sx,
	int sy,
	int sw,
	int sh,
	int x,
	int y,
	bool flipX,
	bool flipY,
	bool usePaletteIndexLines) {
	if (!Graphics::GfxFunctions->DrawSpritePart) {
		return;
	}

	int paletteID;
	if (usePaletteIndexLines) {
		paletteID = PALETTE_INDEX_TABLE_ID;
	}
	else {
		paletteID = Scene::Tilesets[info.TilesetID].PaletteID;
	}

	Graphics::GfxFunctions->DrawSpritePart(info.Sprite,
		info.AnimationIndex,
		info.FrameIndex,
		sx,
		sy,
		sw,
		sh,
		x,
		y,
		flipX,
		flipY,
		1.0f,
		1.0f,
		0.0,
		(int)paletteID);
}
void Graphics::DrawTileLayer_Normal(TileLayer* layer, View* currentView, bool onlyAnimated, int drawTileCollision) {
	float viewX = currentView->X;
	float viewY = currentView->Y;

	int tileWidth = Scene::TileWidth;
	int tileWidthHalf = tileWidth >> 1;
	int tileHeight = Scene::TileHeight;
	int tileHeightHalf = tileHeight >> 1;

	int layerWidthInBits = layer->WidthInBits;
	int layerWidthInPixels = layer->Width * tileWidth;
	int layerHeightInPixels = layer->Height * tileHeight;

	float viewWidth = std::ceil(currentView->GetScaledWidth());
	float viewHeight = std::ceil(currentView->GetScaledHeight());

	int startX = 0, startY = 0;
	int endX = (int)viewWidth + tileWidth;
	int endY = (int)viewHeight + tileHeight;

	float constantScrollH = Scene::Frame * layer->ConstantX;
	float constantScrollV = Scene::Frame * layer->ConstantY;

	int rowStartX = (int)(constantScrollH + (viewX * layer->RelativeX) + layer->OffsetX);
	int srcY = (int)(constantScrollV + (viewY * layer->RelativeY) + layer->OffsetY);

	// Draw more of the view if it is being rotated on the Z axis
	if (currentView->RotateZ != 0.0f) {
		float offsetY = viewHeight;
		float offsetX = viewWidth;

		if (std::abs(currentView->ScaleY) <= 1.0) {
			offsetY *= 0.5;
		}
		else {
			offsetY *= 2.0;
		}

		if (std::abs(currentView->ScaleX) <= 1.0) {
			offsetX *= 0.5;
		}
		else {
			offsetX *= 2.0;
		}

		startY = -offsetY;
		endY += offsetY;
		srcY -= offsetY;

		startX = -offsetX;
		endX += offsetX;
		rowStartX -= offsetX;
	}

	bool usePaletteIndexLines = Graphics::UsePaletteIndexLines && layer->UsePaletteIndexLines;

	TileConfig* baseTileCfg = nullptr;

	if (drawTileCollision != 0) {
		size_t collisionPlane = drawTileCollision - 1;
		if (collisionPlane < Scene::TileCfg.size()) {
			baseTileCfg = Scene::TileCfg[collisionPlane];
		}

		// No tile config?
		if (baseTileCfg == nullptr) {
			return;
		}
	}

	Graphics::BeginTextureBatching();

	for (int dst_y = startY; dst_y < endY; dst_y += tileHeight, srcY += tileHeight) {
		if (srcY < 0 || srcY >= layerHeightInPixels) {
			if ((layer->Flags & SceneLayer::FLAGS_REPEAT_Y) == 0) {
				continue;
			}

			if (srcY < 0) {
				srcY %= layerHeightInPixels;
				srcY = layerHeightInPixels + srcY;
			}
			else {
				srcY %= layerHeightInPixels;
			}
		}

		int srcX = rowStartX;
		for (int dst_x = startX; dst_x < endX; dst_x += tileWidth, srcX += tileWidth) {
			if (srcX < 0 || srcX >= layerWidthInPixels) {
				if ((layer->Flags & SceneLayer::FLAGS_REPEAT_X) == 0) {
					continue;
				}

				if (srcX < 0) {
					srcX %= layerWidthInPixels;
					srcX = layerWidthInPixels + srcX;
				}
				else {
					srcX %= layerWidthInPixels;
				}
			}

			int sourceTileCellX = (srcX / tileWidth) % layer->Width;
			int sourceTileCellY = (srcY / tileHeight) % layer->Height;
			int tile = layer->Tiles[sourceTileCellX +
				(sourceTileCellY << layerWidthInBits)];

			int tileID = tile & TILE_IDENT_MASK;
			if (tileID == Scene::EmptyTile) {
				continue;
			}

			// drawTileCollision != 0 means to exclusively draw tile collision data for this layer
			if (drawTileCollision != 0) {
				Uint32 collision = 0;

				if (drawTileCollision == 1) {
					collision = (tile & TILE_COLLA_MASK) >> 28;
				}
				else {
					collision = (tile & TILE_COLLB_MASK) >> 26;
				}

				if (collision == 0) {
					continue;
				}

				float colorR = 0.0, colorG = 0.0, colorB = 0.0;

				switch (collision) {
				case 1:
					colorR = 0.0;
					colorG = 1.0;
					colorB = 1.0;
					break;
				case 2:
					colorR = 0.0;
					colorG = 0.0;
					colorB = 1.0;
					break;
				case 3:
					colorR = 1.0;
					colorG = 1.0;
					colorB = 1.0;
					break;
				}

				int flipX = (tile & TILE_FLIPX_MASK) != 0;
				int flipY = (tile & TILE_FLIPY_MASK) != 0;
				int tileFlipOffset = ((flipY << 1) | flipX) * Scene::TileCount;

				TileConfig* tileCfg = (&baseTileCfg[tileID] + tileFlipOffset);
				int xx = viewX + (dst_x - (srcX % tileWidth));
				int yy = viewY + (dst_y - (srcY % tileHeight));

				if (baseTileCfg[tileID].IsCeiling) {
					for (int gg = 0; gg < tileWidth; gg++) {
						int col = tileCfg->CollisionBottom[gg];
						if (col < 0xF0) {
							col++;
							BatchRectangleFill(xx, yy, 1, col, colorR, colorG, colorB, 1.0);
						}
						xx++;
					}
				}
				else {
					for (int gg = 0; gg < tileWidth; gg++) {
						int col = tileCfg->CollisionTop[gg];
						if (col < 0xF0) {
							col = tileHeight - col;
							BatchRectangleFill(xx, yy + (tileHeight - col), 1, col, colorR, colorG, colorB, 1.0);
						}
						xx++;
					}
				}

				continue;
			}

			if ((size_t)tileID >= Scene::TileSpriteInfos.size()) {
				continue;
			}

			TileSpriteInfo& info = Scene::TileSpriteInfos[tileID];
			if (onlyAnimated && !info.IsAnimated) {
				continue;
			}

			int srcTX = srcX % tileWidth;
			int srcTY = srcY % tileHeight;

			Graphics::BatchTile(info,
				viewX + ((dst_x - srcTX) + tileWidthHalf),
				viewY + ((dst_y - srcTY) + tileHeightHalf),
				(tile & TILE_FLIPX_MASK) != 0,
				(tile & TILE_FLIPY_MASK) != 0,
				usePaletteIndexLines);
		}
	}

	Graphics::FinishTextureBatching();
}
void Graphics::DrawTileLayer_HorizontalScrollIndexes(TileLayer* layer, View* currentView) {
	int viewWidth = (int)std::ceil(currentView->GetScaledWidth());
	int max_y = (int)std::ceil(currentView->GetScaledHeight());

	int tileWidth = Scene::TileWidth;
	int tileWidthHalf = tileWidth / 2;
	int tileHeight = Scene::TileHeight;
	int tileHeightHalf = tileHeight / 2;

	int layerWidthInBits = layer->WidthInBits;
	int layerWidthInPixels = layer->Width * tileWidth;

	bool usePaletteIndexLines = Graphics::UsePaletteIndexLines && layer->UsePaletteIndexLines;

	Graphics::BeginTextureBatching();

	TileScanLine* scanLine = TileScanLineBuffer;
	for (int dst_y = 0; dst_y < max_y;) {
		Sint64 srcX = scanLine->SrcX >> 16;
		Sint64 srcY = scanLine->SrcY >> 16;

		int tileDrawHeight = 1;
		int check_y = dst_y + 1;
		while (check_y < max_y) {
			if (srcX != TileScanLineBuffer[check_y].SrcX >> 16) {
				break;
			}

			if ((srcY + tileDrawHeight) % tileHeight == 0) {
				break;
			}

			tileDrawHeight++;
			check_y++;
		}

		for (int dst_x = 0; dst_x < viewWidth + tileWidth;
			dst_x += tileWidth, srcX += tileWidth) {
			bool isInLayer = srcX >= 0 && srcX < layerWidthInPixels;
			if (!isInLayer && layer->Flags & SceneLayer::FLAGS_REPEAT_X) {
				if (srcX < 0) {
					srcX %= layerWidthInPixels;
					srcX = layerWidthInPixels + srcX;
				}
				else {
					srcX %= layerWidthInPixels;
				}
				isInLayer = true;
			}

			if (!isInLayer) {
				continue;
			}

			int sourceTileCellX = (srcX / tileWidth) % layer->Width;
			int sourceTileCellY = (srcY / tileHeight) % layer->Height;
			int tile = layer->Tiles[sourceTileCellX +
				(sourceTileCellY << layerWidthInBits)];

			if ((tile & TILE_IDENT_MASK) != Scene::EmptyTile) {
				int tileID = tile & TILE_IDENT_MASK;
				if ((size_t)tileID >= Scene::TileSpriteInfos.size()) {
					continue;
				}

				TileSpriteInfo& info = Scene::TileSpriteInfos[tileID];

				bool flipX = (tile & TILE_FLIPX_MASK) != 0;
				bool flipY = (tile & TILE_FLIPY_MASK) != 0;

				int srcTX = srcX % tileWidth;
				int srcTY = srcY % tileHeight;

				int textureSrcTY = srcTY;
				if (flipY) {
					textureSrcTY = tileHeight - srcTY - tileDrawHeight;
				}

				Graphics::BatchTilePart(info,
					0,
					textureSrcTY,
					tileWidth,
					tileDrawHeight,
					currentView->X + ((dst_x - srcTX) + tileWidthHalf),
					currentView->Y + ((dst_y - srcTY) + tileHeightHalf),
					flipX,
					flipY,
					usePaletteIndexLines);
			}
		}

		scanLine += tileDrawHeight;
		dst_y += tileDrawHeight;
	}

	Graphics::FinishTextureBatching();
}
void Graphics::DrawTileLayer_VerticalScrollIndexes(TileLayer* layer, View* currentView) {
	int viewHeight = (int)std::ceil(currentView->GetScaledHeight());
	int max_x = (int)std::ceil(currentView->GetScaledWidth());

	int tileWidth = Scene::TileWidth;
	int tileWidthHalf = tileWidth / 2;
	int tileHeight = Scene::TileHeight;
	int tileHeightHalf = tileHeight / 2;

	int layerWidthInBits = layer->WidthInBits;
	int layerHeightInPixels = layer->Height * tileWidth;

	bool usePaletteIndexLines = Graphics::UsePaletteIndexLines && layer->UsePaletteIndexLines;

	Graphics::BeginTextureBatching();

	TileScanLine* scanLine = TileScanLineBuffer;
	for (int dst_x = 0; dst_x < max_x;) {
		Sint64 srcX = scanLine->SrcX >> 16;
		Sint64 srcY = scanLine->SrcY >> 16;

		int tileDrawWidth = 1;
		int check_x = dst_x + 1;
		while (check_x < max_x) {
			if (srcY != TileScanLineBuffer[check_x].SrcY >> 16) {
				break;
			}

			if ((srcX + tileDrawWidth) % tileWidth == 0) {
				break;
			}

			tileDrawWidth++;
			check_x++;
		}

		for (int dst_y = 0; dst_y < viewHeight + tileHeight; dst_y += tileHeight, srcY += tileHeight) {
			bool isInLayer = srcY >= 0 && srcY < layerHeightInPixels;
			if (!isInLayer && layer->Flags & SceneLayer::FLAGS_REPEAT_X) {
				if (srcY < 0) {
					srcY %= layerHeightInPixels;
					srcY = layerHeightInPixels + srcY;
				}
				else {
					srcY %= layerHeightInPixels;
				}
				isInLayer = true;
			}

			if (!isInLayer) {
				continue;
			}

			int sourceTileCellX = (srcX / tileWidth) % layer->Width;
			int sourceTileCellY = (srcY / tileHeight) % layer->Height;
			int tile = layer->Tiles[sourceTileCellX + (sourceTileCellY << layerWidthInBits)];

			if ((tile & TILE_IDENT_MASK) != Scene::EmptyTile) {
				int tileID = tile & TILE_IDENT_MASK;
				if ((size_t)tileID >= Scene::TileSpriteInfos.size()) {
					continue;
				}

				TileSpriteInfo& info = Scene::TileSpriteInfos[tileID];

				bool flipX = (tile & TILE_FLIPX_MASK) != 0;
				bool flipY = (tile & TILE_FLIPY_MASK) != 0;

				int srcTX = srcX % tileWidth;
				int srcTY = srcY % tileHeight;

				int textureSrcTX = srcTX;
				if (flipX) {
					textureSrcTX = tileWidth - srcTX - tileDrawWidth;
				}

				Graphics::BatchTilePart(info,
					textureSrcTX,
					0,
					tileDrawWidth,
					tileHeight,
					currentView->X + ((dst_x - srcTX) + tileWidthHalf),
					currentView->Y + ((dst_y - srcTY) + tileHeightHalf),
					flipX,
					flipY,
					usePaletteIndexLines);
			}
		}

		scanLine += tileDrawWidth;
		dst_x += tileDrawWidth;
	}

	Graphics::FinishTextureBatching();
}
bool Graphics::CanDrawBufferedTileLayer(TileLayer* layer) {
	if (!Graphics::GfxFunctions->DrawBufferedTileLayer) {
		return false;
	}

	if (!layer->UsingTileBuffers || layer->UsingScrollIndexes) {
		return false;
	}

	if ((layer->Flags & (SceneLayer::FLAGS_REPEAT_X | SceneLayer::FLAGS_REPEAT_Y)) != 0) {
		return false;
	}

	return true;
}
void Graphics::DrawBufferedTileLayer(TileLayer* layer, View* currentView) {
	Graphics::GfxFunctions->DrawBufferedTileLayer(layer);

	Graphics::DrawTileLayer_Normal(layer, currentView, true);
}
void Graphics::DrawSceneLayer(SceneLayer* layer,
	View* currentView,
	int layerIndex,
	bool useCustomFunction) {
	if (layer->UsingCustomRenderFunction && useCustomFunction) {
		Graphics::RunCustomSceneLayerFunction(&layer->CustomRenderFunction, layerIndex);
		return;
	}

	// If possible, uses optimized software-renderer call instead.
	if (Graphics::GfxFunctions == &SoftwareRenderer::BackendFunctions &&
		layer->Type == SceneLayer::TYPE_TILE) {
		SoftwareRenderer::DrawTileLayer((TileLayer*)layer, layerIndex, currentView);
		return;
	}

	Shader* shader = (Shader*)layer->CurrentShader;
	if (shader) {
		Graphics::SetUserShader(shader);
	}

	switch (layer->Type) {
	case SceneLayer::TYPE_TILE:
		DrawTileLayer((TileLayer*)layer, currentView);
		break;
	case SceneLayer::TYPE_IMAGE:
		DrawImageLayer((ImageLayer*)layer, currentView);
		break;
	}

	if (shader) {
		Graphics::SetUserShader(nullptr);
	}
}
void Graphics::DrawTileLayer(TileLayer* layer, View* currentView) {
	if (Scene::Tilesets.size() == 0) {
		return;
	}

	if (Graphics::CanDrawBufferedTileLayer(layer)) {
		bool updateViewMatrix = layer->RelativeX != 1.0f || layer->RelativeY != 1.0f ||
			layer->ConstantX != 0.0f || layer->ConstantX != 0.0f ||
			layer->OffsetX != 0.0f || layer->OffsetY != 0.0f;
		if (updateViewMatrix) {
			float constantScrollH = Scene::Frame * layer->ConstantX;
			float constantScrollV = Scene::Frame * layer->ConstantY;

			float viewX = (int)(constantScrollH + (currentView->X * layer->RelativeX) +
				layer->OffsetX);
			float viewY = (int)(constantScrollV + (currentView->Y * layer->RelativeY) +
				layer->OffsetY);

			Graphics::Save();
			Scene::SetupViewMatrices(currentView, viewX, viewY, currentView->Z);
		}

		Graphics::DrawBufferedTileLayer(layer, currentView);

		if (updateViewMatrix) {
			Graphics::Restore();
		}
	}
	else if (layer->UsingScrollIndexes) {
		Graphics::DrawTileLayer_InitTileScanLines(layer, currentView);

		switch (layer->DrawBehavior) {
		case DrawBehavior_HorizontalParallax:
			Graphics::DrawTileLayer_HorizontalScrollIndexes(layer, currentView);
			break;
		case DrawBehavior_VerticalParallax:
			Graphics::DrawTileLayer_VerticalScrollIndexes(layer, currentView);
			break;
		case DrawBehavior_CustomTileScanLines:
			break;
		}
	}
	else {
		Graphics::DrawTileLayer_Normal(layer, currentView, false);
	}

	if ((layer->Flags & SceneLayer::FLAGS_COLLIDEABLE) != 0 && Scene::ShowTileCollisionFlag != 0) {
		DrawTileLayer_Normal(layer, currentView, false, Scene::ShowTileCollisionFlag);
	}
}
void Graphics::DrawImageLayer(ImageLayer* layer, View* currentView) {
	Image* image = layer->ImagePtr;
	if (!image || !image->TexturePtr) {
		return;
	}

	float viewX = currentView->X;
	float viewY = currentView->Y;

	float constantScrollH = Scene::Frame * layer->ConstantX;
	float constantScrollV = Scene::Frame * layer->ConstantY;

	float x = -(constantScrollH + (viewX * layer->RelativeX) + layer->OffsetX);
	float y = -(constantScrollV + (viewY * layer->RelativeY) + layer->OffsetY);

	Uint32 repeatFlags =
		layer->Flags & (SceneLayer::FLAGS_REPEAT_X | SceneLayer::FLAGS_REPEAT_Y);
	if (repeatFlags == 0) {
		Graphics::DrawTexture(image->TexturePtr,
			0,
			0,
			image->TexturePtr->Width,
			image->TexturePtr->Height,
			viewX + x,
			viewY + y,
			image->TexturePtr->Width,
			image->TexturePtr->Height,
			0);
		return;
	}

	float viewWidth, viewHeight;

	Translate(viewX, viewY, 0.0f);

	switch (repeatFlags) {
	case SceneLayer::FLAGS_REPEAT_X:
		viewWidth = std::ceil(currentView->GetScaledWidth());
		DrawTextureLoopHorizontal(image->TexturePtr, x, y, viewWidth);
		break;
	case SceneLayer::FLAGS_REPEAT_Y:
		viewHeight = std::ceil(currentView->GetScaledHeight());
		DrawTextureLoopVertical(image->TexturePtr, x, y, viewHeight);
		break;
	case SceneLayer::FLAGS_REPEAT_X | SceneLayer::FLAGS_REPEAT_Y:
		viewWidth = std::ceil(currentView->GetScaledWidth());
		viewHeight = std::ceil(currentView->GetScaledHeight());
		DrawTextureLoopHV(image->TexturePtr, x, y, viewWidth, viewHeight);
		break;
	}

	Translate(-viewX, -viewY, 0.0f);
}
void Graphics::DrawTextureLoopHorizontal(Texture* texture, float x, float y, float maxWidth) {
	int max = std::ceil(maxWidth / texture->Width) + 1;

	if (x > 0) {
		x = fmod(x, texture->Width);
		x -= texture->Width;
	}
	else {
		x = fmod(x, texture->Width);
	}

	for (int i = 0; i < max; i++) {
		if (x > maxWidth) {
			break;
		}

		Graphics::DrawTexture(texture,
			0,
			0,
			texture->Width,
			texture->Height,
			x,
			y,
			texture->Width,
			texture->Height,
			0);

		x += texture->Width;
	}
}
void Graphics::DrawTextureLoopVertical(Texture* texture, float x, float y, float maxHeight) {
	int max = std::ceil(maxHeight / texture->Height) + 1;

	if (y > 0) {
		y = fmod(y, texture->Height);
		y -= texture->Height;
	}
	else {
		y = fmod(y, texture->Height);
	}

	for (int i = 0; i < max; i++) {
		if (y > maxHeight) {
			break;
		}

		Graphics::DrawTexture(texture,
			0,
			0,
			texture->Width,
			texture->Height,
			x,
			y,
			texture->Width,
			texture->Height,
			0);

		y += texture->Height;
	}
}
void Graphics::DrawTextureLoopHV(Texture* texture,
	float x,
	float y,
	float maxWidth,
	float maxHeight) {
	int maxW = std::ceil(maxWidth / texture->Width) + 1;
	int maxH = std::ceil(maxHeight / texture->Height) + 1;

	float xStart = fmod(x, texture->Width);
	if (x > 0) {
		xStart -= texture->Width;
	}

	if (y > 0) {
		y = fmod(y, texture->Height);
		y -= texture->Height;
	}
	else {
		y = fmod(y, texture->Height);
	}

	for (int ly = 0; ly < maxH; ly++) {
		if (y > maxHeight) {
			break;
		}

		float drawX = xStart;

		for (int lx = 0; lx < maxW; lx++) {
			if (drawX > maxWidth) {
				break;
			}

			Graphics::DrawTexture(texture,
				0,
				0,
				texture->Width,
				texture->Height,
				drawX,
				y,
				texture->Width,
				texture->Height,
				0);

			drawX += texture->Width;
		}

		y += texture->Height;
	}
}
void Graphics::RunCustomSceneLayerFunction(ObjFunction* func, int layerIndex) {
#ifdef HSL_VM
	if (!Application::GlobalScriptManager) {
		return;
	}

	VMThread* thread = &Application::GlobalScriptManager->Threads[0];
	if (func->Arity == 0) {
		thread->RunEntityFunction(func, 0);
	}
	else {
		thread->Push(INTEGER_VAL(layerIndex));
		thread->RunEntityFunction(func, 1);
	}
#endif
}

void Graphics::BeginTextureBatching() {
	if (Graphics::SupportsBatching && Graphics::GfxFunctions->BeginTextureBatching) {
		Graphics::GfxFunctions->BeginTextureBatching();
	}
}
void Graphics::BatchRectangleFill(float x, float y, float w, float h, float r, float g, float b, float a) {
	if (Graphics::SupportsBatching && Graphics::GfxFunctions->BatchRectangleFill) {
		Graphics::GfxFunctions->BatchRectangleFill(x, y, w, h, r, g, b, a);
	}
	else if (Graphics::GfxFunctions->FillRectangle) {
		SetBlendColor(r, g, b, a);

		Graphics::GfxFunctions->FillRectangle(x, y, w, h);
	}
}
void Graphics::BatchTile(TileSpriteInfo& info, int x, int y, bool flipX, bool flipY, bool usePaletteIndexLines) {
	int paletteID;
	if (usePaletteIndexLines) {
		paletteID = PALETTE_INDEX_TABLE_ID;
	}
	else {
		paletteID = Scene::Tilesets[info.TilesetID].PaletteID;
	}

	if (Graphics::SupportsBatching && Graphics::GfxFunctions->BatchSprite) {
		Graphics::GfxFunctions->BatchSprite(info.Sprite,
			info.AnimationIndex,
			info.FrameIndex,
			x,
			y,
			flipX,
			flipY,
			1.0f,
			1.0f,
			(int)paletteID);
	}
	else if (Graphics::GfxFunctions->DrawSprite) {
		Graphics::GfxFunctions->DrawSprite(info.Sprite,
			info.AnimationIndex,
			info.FrameIndex,
			x,
			y,
			flipX,
			flipY,
			1.0f,
			1.0f,
			0.0f,
			(int)paletteID);
	}
}
void Graphics::BatchTilePart(TileSpriteInfo& info,
	int sx,
	int sy,
	int sw,
	int sh,
	int x,
	int y,
	bool flipX,
	bool flipY,
	bool usePaletteIndexLines) {
	int paletteID;
	if (usePaletteIndexLines) {
		paletteID = PALETTE_INDEX_TABLE_ID;
	}
	else {
		paletteID = Scene::Tilesets[info.TilesetID].PaletteID;
	}

	if (Graphics::SupportsBatching && Graphics::GfxFunctions->BatchSpritePart) {
		Graphics::GfxFunctions->BatchSpritePart(info.Sprite,
			info.AnimationIndex,
			info.FrameIndex,
			sx,
			sy,
			sw,
			sh,
			x,
			y,
			flipX,
			flipY,
			1.0f,
			1.0f,
			(int)paletteID);
	}
	else {
		Graphics::GfxFunctions->DrawSpritePart(info.Sprite,
			info.AnimationIndex,
			info.FrameIndex,
			sx,
			sy,
			sw,
			sh,
			x,
			y,
			flipX,
			flipY,
			1.0f,
			1.0f,
			0.0f,
			(int)paletteID);
	}
}
void Graphics::FinishTextureBatching() {
	if (Graphics::SupportsBatching && Graphics::GfxFunctions->FinishTextureBatching) {
		Graphics::GfxFunctions->FinishTextureBatching();
	}
}

// 3D drawing
void Graphics::DrawPolygon3D(void* data,
	int vertexCount,
	int vertexFlag,
	Texture* texture,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	if (Graphics::GfxFunctions->DrawPolygon3D) {
		Graphics::GfxFunctions->DrawPolygon3D(
			data, vertexCount, vertexFlag, texture, modelMatrix, normalMatrix);
	}
}
void Graphics::DrawSceneLayer3D(void* layer,
	int sx,
	int sy,
	int sw,
	int sh,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	if (Graphics::GfxFunctions->DrawSceneLayer3D) {
		Graphics::GfxFunctions->DrawSceneLayer3D(
			layer, sx, sy, sw, sh, modelMatrix, normalMatrix);
	}
}
void Graphics::DrawModel(void* model,
	Uint16 animation,
	Uint32 frame,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	if (Graphics::GfxFunctions->DrawModel) {
		Graphics::GfxFunctions->DrawModel(
			model, animation, frame, modelMatrix, normalMatrix);
	}
}
void Graphics::DrawModelSkinned(void* model,
	Uint16 armature,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	if (Graphics::GfxFunctions->DrawModelSkinned) {
		Graphics::GfxFunctions->DrawModelSkinned(
			model, armature, modelMatrix, normalMatrix);
	}
}
void Graphics::DrawVertexBuffer(Uint32 vertexBufferIndex,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	if (Graphics::GfxFunctions->DrawVertexBuffer) {
		Graphics::GfxFunctions->DrawVertexBuffer(
			vertexBufferIndex, modelMatrix, normalMatrix);
	}
}
void Graphics::BindVertexBuffer(Uint32 vertexBufferIndex) {
	if (vertexBufferIndex >= MAX_VERTEX_BUFFERS) {
		UnbindVertexBuffer();
		return;
	}

	if (Graphics::GfxFunctions->BindVertexBuffer) {
		Graphics::GfxFunctions->BindVertexBuffer(vertexBufferIndex);
	}
	CurrentVertexBuffer = vertexBufferIndex;
}
void Graphics::UnbindVertexBuffer() {
	if (Graphics::GfxFunctions->UnbindVertexBuffer) {
		Graphics::GfxFunctions->UnbindVertexBuffer();
	}
	CurrentVertexBuffer = -1;
}
void Graphics::BindScene3D(Uint32 sceneIndex) {
	if (sceneIndex >= MAX_3D_SCENES) {
		return;
	}

	Scene3D* scene = &Graphics::Scene3Ds[sceneIndex];

	if (!scene->UseCustomProjectionMatrix) {
		View* currentView = Graphics::CurrentView;
		if (currentView) {
			float fov = scene->FOV * M_PI / 180.0f;
			float aspect = currentView->Width / currentView->Height;
			Graphics::MakePerspectiveMatrix(&scene->ProjectionMatrix,
				fov,
				scene->NearClippingPlane,
				scene->FarClippingPlane,
				aspect);
		}
	}

	if (Graphics::GfxFunctions->BindScene3D) {
		Graphics::GfxFunctions->BindScene3D(sceneIndex);
	}
	CurrentScene3D = sceneIndex;
}
void Graphics::ClearScene3D(Uint32 sceneIndex) {
	if (sceneIndex >= MAX_3D_SCENES) {
		return;
	}

	Scene3D* scene = &Graphics::Scene3Ds[sceneIndex];
	scene->Clear();

	if (Graphics::GfxFunctions->ClearScene3D) {
		Graphics::GfxFunctions->ClearScene3D(sceneIndex);
	}
}
void Graphics::DrawScene3D(Uint32 sceneIndex, Uint32 drawMode) {
	if (Graphics::GfxFunctions->DrawScene3D) {
		Graphics::GfxFunctions->DrawScene3D(sceneIndex, drawMode);
	}
}

int Graphics::CreateScene3D(int unloadPolicy) {
	for (Uint32 i = 0; i < MAX_3D_SCENES; i++) {
		if (!Graphics::Scene3Ds[i].Initialized) {
			Graphics::InitScene3D(i, 0);
			Graphics::Scene3Ds[i].UnloadPolicy = unloadPolicy;
			return (int)i;
		}
	}

	return -1;
}
void Graphics::DeleteScene3D(Uint32 sceneIndex) {
	if (sceneIndex >= MAX_3D_SCENES) {
		return;
	}

	Scene3D* scene = &Graphics::Scene3Ds[sceneIndex];
	if (scene->Initialized) {
		if (Graphics::Internal.DeleteVertexBuffer) {
			Graphics::Internal.DeleteVertexBuffer(scene->Buffer);
		}
		else {
			delete scene->Buffer;
		}

		scene->Initialized = false;
	}
}
void Graphics::InitScene3D(Uint32 sceneIndex, Uint32 numVertices) {
	if (sceneIndex >= MAX_3D_SCENES) {
		return;
	}

	Scene3D* scene = &Graphics::Scene3Ds[sceneIndex];

	Matrix4x4 viewMat;
	Matrix4x4::Identity(&viewMat);
	scene->SetViewMatrix(&viewMat);

	if (!numVertices) {
		numVertices = 192;
	}

	if (Graphics::Internal.CreateVertexBuffer) {
		scene->Buffer = (VertexBuffer*)Graphics::Internal.CreateVertexBuffer(numVertices);
	}
	else {
		scene->Buffer = new VertexBuffer(numVertices);
	}

	scene->ClipPolygons = true;
	scene->Initialized = true;
	scene->UnloadPolicy = SCOPE_GAME;

	scene->Clear();
}

void Graphics::MakeSpritePolygon(VertexAttribute data[4],
	float x,
	float y,
	float z,
	int flipX,
	int flipY,
	float scaleX,
	float scaleY,
	Texture* texture,
	int frameX,
	int frameY,
	int frameW,
	int frameH) {
	data[3].Position.X = FP16_TO(x);
	data[3].Position.Y = FP16_TO(y - (frameH * scaleY));
	data[3].Position.Z = FP16_TO(z);

	data[2].Position.X = FP16_TO(x + (frameW * scaleX));
	data[2].Position.Y = FP16_TO(y - (frameH * scaleY));
	data[2].Position.Z = FP16_TO(z);

	data[1].Position.X = FP16_TO(x + (frameW * scaleX));
	data[1].Position.Y = FP16_TO(y);
	data[1].Position.Z = FP16_TO(z);

	data[0].Position.X = FP16_TO(x);
	data[0].Position.Y = FP16_TO(y);
	data[0].Position.Z = FP16_TO(z);

	for (int i = 0; i < 4; i++) {
		data[i].Normal.X = data[i].Normal.Y = data[i].Normal.Z = data[i].Normal.W = 0;
		data[i].Position.W = 0;
	}

	Graphics::MakeSpritePolygonUVs(data, flipX, flipY, texture, frameX, frameY, frameW, frameH);
}
void Graphics::MakeSpritePolygonUVs(VertexAttribute data[4],
	int flipX,
	int flipY,
	Texture* texture,
	int frameX,
	int frameY,
	int frameW,
	int frameH) {
	Sint64 textureWidth = FP16_TO(texture->Width);
	Sint64 textureHeight = FP16_TO(texture->Height);

	int uv_left = frameX;
	int uv_right = frameX + frameW;
	int uv_top = frameY;
	int uv_bottom = frameY + frameH;

	Sint64 insetU = FP16_DIVIDE(FP16_TO(1), textureWidth) >> 2;
	Sint64 insetV = FP16_DIVIDE(FP16_TO(1), textureHeight) >> 2;

	Sint64 frameLeft = FP16_DIVIDE(FP16_TO(uv_left), textureWidth) + insetU;
	Sint64 frameRight = FP16_DIVIDE(FP16_TO(uv_right), textureWidth) - insetU;
	Sint64 frameTop = FP16_DIVIDE(FP16_TO(uv_top), textureHeight) + insetV;
	Sint64 frameBottom = FP16_DIVIDE(FP16_TO(uv_bottom), textureHeight) - insetV;

	Sint64 left_u, right_u, top_v, bottom_v;

	if (flipX) {
		left_u = frameRight;
		right_u = frameLeft;
	}
	else {
		left_u = frameLeft;
		right_u = frameRight;
	}

	if (flipY) {
		top_v = frameBottom;
		bottom_v = frameTop;
	}
	else {
		top_v = frameTop;
		bottom_v = frameBottom;
	}

	data[3].UV.X = left_u;
	data[3].UV.Y = bottom_v;

	data[2].UV.X = right_u;
	data[2].UV.Y = bottom_v;

	data[1].UV.X = right_u;
	data[1].UV.Y = top_v;

	data[0].UV.X = left_u;
	data[0].UV.Y = top_v;
}

void Graphics::MakeFrameBufferID(ISprite* sprite) {
	if (Graphics::GfxFunctions->MakeFrameBufferID) {
		Graphics::GfxFunctions->MakeFrameBufferID(sprite);
	}
}
void Graphics::DeleteFrameBufferID(ISprite* sprite) {
	if (Graphics::GfxFunctions->DeleteFrameBufferID) {
		Graphics::GfxFunctions->DeleteFrameBufferID(sprite);
	}
}

bool Graphics::CanBuildLayerTileBuffers(TileLayer* layer) {
	if (Scene::Tilesets.size() == 0) {
		return false;
	}

	if (layer->UsingScrollIndexes) {
		return false;
	}

	if ((layer->Flags & (SceneLayer::FLAGS_REPEAT_X | SceneLayer::FLAGS_REPEAT_Y)) != 0) {
		return false;
	}

	return true;
}

void Graphics::MakeLayerTileBuffers(SceneLayer* layer) {
	if (!Graphics::GfxFunctions->MakeLayerTileBuffers) {
		return;
	}

	if (layer->Type != SceneLayer::TYPE_TILE) {
		return;
	}

	if (!Graphics::CanBuildLayerTileBuffers((TileLayer*)layer)) {
		return;
	}

	if (Graphics::GfxFunctions->MakeLayerTileBuffers) {
		Graphics::GfxFunctions->MakeLayerTileBuffers((TileLayer*)layer);
	}
}
void Graphics::DeleteLayerTileBuffers(SceneLayer* layer) {
	if (!Graphics::GfxFunctions->DeleteLayerTileBuffers) {
		return;
	}

	if (layer->Type != SceneLayer::TYPE_TILE) {
		return;
	}

	Graphics::GfxFunctions->DeleteLayerTileBuffers((TileLayer*)layer);
}

void Graphics::RefreshTileBuffersForTileset(SceneLayer* layer, size_t tilesetIndex) {
	if (!Graphics::GfxFunctions->RefreshTileBuffersForTileset) {
		return;
	}

	if (layer->Type != SceneLayer::TYPE_TILE) {
		return;
	}

	Graphics::GfxFunctions->RefreshTileBuffersForTileset((TileLayer*)layer, tilesetIndex);
}
void Graphics::DeleteTileBuffersForTileset(SceneLayer* layer, size_t tilesetIndex) {
	if (!Graphics::GfxFunctions->DeleteTileBuffersForTileset) {
		return;
	}

	if (layer->Type != SceneLayer::TYPE_TILE) {
		return;
	}

	Graphics::GfxFunctions->DeleteTileBuffersForTileset((TileLayer*)layer, tilesetIndex);
}
void Graphics::UpdateBufferedLayerTile(SceneLayer* layer, int x, int y) {
	if (!Graphics::GfxFunctions->UpdateBufferedLayerTile) {
		return;
	}

	if (layer->Type != SceneLayer::TYPE_TILE) {
		return;
	}

	Graphics::GfxFunctions->UpdateBufferedLayerTile((TileLayer*)layer, x, y);
}
void Graphics::RefreshLayerTileAnimations(SceneLayer* layer) {
	if (!Graphics::GfxFunctions->RefreshLayerTileAnimations) {
		return;
	}

	if (layer->Type != SceneLayer::TYPE_TILE) {
		return;
	}

	Graphics::GfxFunctions->RefreshLayerTileAnimations((TileLayer*)layer);
}

void Graphics::SetDepthTesting(bool enabled) {
	if (Graphics::GfxFunctions->SetDepthTesting) {
		Graphics::GfxFunctions->SetDepthTesting(enabled);
	}
}

bool Graphics::SpriteRangeCheck(ISprite* sprite, int animation, int frame) {
	// #ifdef DEBUG
	if (!sprite) {
		return true;
	}
	if (animation < 0 || animation >= (int)sprite->Animations.size()) {
		char message[128];
		snprintf(message,
			sizeof message,
			"Animation %d does not exist in sprite %s!",
			animation,
			sprite->Filename);
		throw std::runtime_error(message);
	}
	if (frame < 0 || frame >= (int)sprite->Animations[animation].Frames.size()) {
		char message[128];
		snprintf(message,
			sizeof message,
			"Frame %d in animation \"%s\" does not exist in sprite %s!",
			frame,
			sprite->Animations[animation].Name,
			sprite->Filename);
		throw std::runtime_error(message);
	}
	// #endif
	return false;
}

void Graphics::ConvertFromARGBtoNative(Uint32* colors, int count) {
	ColorUtils::Convert(colors, count, PixelFormat_ARGB8888, Graphics::PreferredPixelFormat);
}
void Graphics::ConvertFromNativeToARGB(Uint32* colors, int count) {
	ColorUtils::Convert(colors, count, Graphics::PreferredPixelFormat, PixelFormat_ARGB8888);
}

void Graphics::SetStencilEnabled(bool enabled) {
	Graphics::StencilEnabled = enabled;

	if (Graphics::GfxFunctions->SetStencilEnabled) {
		Graphics::GfxFunctions->SetStencilEnabled(enabled);
	}
}
void Graphics::SetStencilTestFunc(int stencilTest) {
	if (stencilTest >= StencilTest_Never && stencilTest <= StencilTest_GEqual) {
		StencilTest = stencilTest;
		if (Graphics::GfxFunctions->SetStencilTestFunc) {
			Graphics::GfxFunctions->SetStencilTestFunc(stencilTest);
		}
	}
}
void Graphics::SetStencilPassFunc(int stencilOp) {
	if (stencilOp >= StencilOp_Keep && stencilOp <= StencilOp_DecrWrap) {
		StencilOpPass = stencilOp;
		if (Graphics::GfxFunctions->SetStencilPassFunc) {
			Graphics::GfxFunctions->SetStencilPassFunc(stencilOp);
		}
	}
}
void Graphics::SetStencilFailFunc(int stencilOp) {
	if (stencilOp >= StencilOp_Keep && stencilOp <= StencilOp_DecrWrap) {
		StencilOpFail = stencilOp;
		if (Graphics::GfxFunctions->SetStencilFailFunc) {
			Graphics::GfxFunctions->SetStencilFailFunc(stencilOp);
		}
	}
}
void Graphics::SetStencilValue(int value) {
	if (value < 0) {
		value = 0;
	}
	else if (value > 255) {
		value = 255;
	}
	if (Graphics::GfxFunctions->SetStencilValue) {
		Graphics::GfxFunctions->SetStencilValue(value);
	}
}
void Graphics::SetStencilMask(int mask) {
	if (mask < 0) {
		mask = 0;
	}
	else if (mask > 255) {
		mask = 255;
	}
	if (Graphics::GfxFunctions->SetStencilMask) {
		Graphics::GfxFunctions->SetStencilMask(mask);
	}
}
void Graphics::ClearStencil() {
	if (Graphics::GfxFunctions->ClearStencil) {
		Graphics::GfxFunctions->ClearStencil();
	}
}
void Graphics::SetDotPattern(int mask) {
	SetDotPatternX(mask);
	SetDotPatternY(mask);
}
void Graphics::SetDotPatternX(int mask) {
	if (mask < 0) {
		mask = 0;
	}

	DotPatternX = mask;
}
void Graphics::SetDotPatternY(int mask) {
	if (mask < 0) {
		mask = 0;
	}

	DotPatternY = mask;
}
void Graphics::SetDotPatternOffsetX(int offset) {
	DotPatternOffsetX = offset;
}
void Graphics::SetDotPatternOffsetY(int offset) {
	DotPatternOffsetY = offset;
}
