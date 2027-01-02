#ifdef USING_OPENGL

#include <Engine/Rendering/GL/GLRenderer.h>
#include <Engine/Rendering/GL/GLShaderBuilder.h>
#include <Engine/Rendering/GL/Structs.h>

#include <Engine/Application.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/Error.h>
#include <Engine/Rendering/3D.h>
#include <Engine/Rendering/ModelRenderer.h>
#include <Engine/Rendering/PolygonRenderer.h>
#include <Engine/Rendering/Scene3D.h>
#include <Engine/Rendering/Texture.h>
#include <Engine/Rendering/VertexBuffer.h>
#include <Engine/Utilities/ColorUtils.h>

#ifdef HAVE_GL_PERFSTATS
#include <Engine/Diagnostics/Clock.h>
#endif

SDL_GLContext GLRenderer::Context = NULL;

GLShader* GLRenderer::CurrentShader = NULL;

GLShaderContainer* GLRenderer::ShaderShape = NULL;
#ifdef GL_HAVE_YUV
GLShader* GLRenderer::ShaderYUV = NULL;
#endif

GLint GLRenderer::DefaultFramebuffer;
GLint GLRenderer::DefaultRenderbuffer;

GLuint GLRenderer::BufferCircleFill;
GLuint GLRenderer::BufferCircleStroke;
GLuint GLRenderer::BufferSquareFill;

GL_Vec2 GL_CircleUnit[361];
GL_Vec2 GL_ThickCircleVertices[361 * 2];

Texture* GL_LastTexture = nullptr;

GL_TextureData* GL_PaletteTexture = nullptr;
GL_TextureData* GL_PaletteIndexTexture = nullptr;

unsigned GL_ScreenTextureWidth = 0;
unsigned GL_ScreenTextureHeight = 0;

Texture* GL_ScreenTexture = nullptr;
bool GL_ScreenTextureDirty = true;
bool GL_MatchDraw = false;

GLenum GL_StencilOpFail = GL_KEEP;
GLenum GL_StencilOpPass = GL_KEEP;
GLenum GL_StencilFuncTest = GL_ALWAYS;
int GL_StencilValue = 0;
int GL_StencilMask = 0xFF;

bool UseDepthTesting = true;
float RetinaScale = 1.0;

int CurrentFilter = Filter_NONE;

PolygonRenderer polyRenderer;

// TODO:
// RetinaScale should belong to the texture (specifically
// TARGET_TEXTURES), and drawing functions should scale based on the
// current render target.

struct GL_TextureBatchState {
	Texture* TexturePtr;
	int PaletteID;
	std::vector<GL_AnimFrameVert> Data;
};

struct GL_VertexBufferEntry {
	float X, Y, Z;
	float TextureU, TextureV;
	float ColorR, ColorG, ColorB, ColorA;
	float NormalX, NormalY, NormalZ;
};
struct GL_VertexBufferFace {
	Uint32 NumVertices;
	Uint32 VertexIndex;
	bool UseMaterial;
	FaceMaterial MaterialInfo;
	Uint8 Opacity;
	Uint8 BlendMode;
	Uint32 DrawFlags;
	GLenum PrimitiveType;
	bool UseCulling;
	GLenum CullMode;
	GL_VertexBufferEntry* Data;
	GLshort VertexIndices[3];
};
struct GL_VertexBuffer {
	vector<GL_VertexBufferFace>* Faces;
	vector<GL_VertexBufferEntry*>* Entries;
	Uint32 Capacity;
	vector<vector<Uint32>*> VertexIndexList;
	void* VertexIndexBuffer;
	size_t VertexIndexBufferCapacity;
	bool UseVertexIndices;
	bool Changed;
};
struct GL_State {
	GL_VertexBufferEntry* VertexAtrribs;
	bool CullFace;
	unsigned CullMode;
	unsigned WindingOrder;
	GLShader* Shader;
	Texture* TexturePtr;
	bool UseMaterial;
	bool UseTexture;
	bool UsePalette;
	bool DepthMask;
	unsigned BlendMode;
	Uint32 DrawFlags;
	GLenum PrimitiveType;
	float DiffuseColor[4];
	float SpecularColor[4];
	float AmbientColor[4];
	float FogColor[4];
	float FogParams[4];
	unsigned FogMode;
};
struct GL_PerfStats {
	unsigned StateChanges;
	unsigned DrawCalls;
	bool UpdatedVertexBuffer;
	double Time;
};
struct GL_Scene3DBatch {
	bool ShouldDraw;
	vector<Uint32> VertexIndices;
};

GLenum GL_VertexIndexBufferFormat;
size_t GL_VertexIndexBufferMaxElements;
size_t GL_VertexIndexBufferStride;

GLenum GL_ActiveTexture;
GLenum GL_ActiveCullMode;
bool GL_ClippingEnabled;

int GL_CurrentTextureUnit = 0;

bool GL_TextureBatchingEnabled = false;
GL_TextureBatchState GL_CurrentTextureBatch;

void GL_PrepareScreenTexture(bool onlyIfDirty);
void GL_MakeYUVShader();

#ifdef HAVE_GL_PERFSTATS
#define PERF_START(p) (p).Time = Clock::GetTicks()
#define PERF_STATE_CHANGE(p) (p).StateChanges++
#define PERF_DRAW_CALL(p) (p).DrawCalls++
#define PERF_END(p) (p).Time = Clock::GetTicks() - (p).Time
#else
#define PERF_START(p)
#define PERF_STATE_CHANGE(p)
#define PERF_DRAW_CALL(p)
#define PERF_END(p)
#endif

void GL_MakeShaders() {
	GLShader::InitIncludes();

	try {
		GLRenderer::ShaderShape = new GLShaderContainer();
	} catch (const std::runtime_error& error) {
		Error::Fatal("Could not compile base shader! Error:\n%s", error.what());
	}

	if (Graphics::PrecompileShaders) {
		GLRenderer::ShaderShape->Precompile();
	}
	else {
		GLRenderer::ShaderShape->Init();
	}

#ifdef GL_HAVE_YUV
	try {
		GLRenderer::ShaderYUV = GL_MakeYUVShader();
	} catch (const std::runtime_error& error) {
		Log::Print(
			Log::LOG_ERROR, "Could not compile YUV shader! Error:\n%s", error.what());
		Log::Print(Log::LOG_ERROR, "Video rendering will be disabled.");
	}
#endif
}
#ifdef GL_HAVE_YUV
GLShader* GL_MakeYUVShader() {
	GLShaderLinkage vsIn = {0};
	GLShaderLinkage vsOut = {0};
	GLShaderLinkage fsIn = {0};
	GLShaderUniforms vsUni = {0};
	GLShaderUniforms fsUni = {0};
	GLShaderOptions options = {0};

	vsIn.link_position = true;
	vsIn.link_uv = vsOut.link_uv = fsIn.link_uv = true;
	vsUni.u_matrix = true;
	fsUni.u_color = true;
	fsUni.u_yuv = true;
	options.IsYUV = true;

	GLShaderBuilder vs = GLShaderBuilder::Vertex(vsIn, vsOut, vsUni, options);
	GLShaderBuilder fs = GLShaderBuilder::Fragment(fsIn, fsUni, options);

	return new GLShader(vs.GetText(), fs.GetText());
}
#endif
void GL_MakeShapeBuffers() {
	GL_Vec2 verticesSquareFill[4];
	GL_Vec3 verticesCircleFill[362];
	GL_Vec3 verticesCircleStroke[361];

	// Fill Square
	verticesSquareFill[0] = GL_Vec2{0.0f, 0.0f};
	verticesSquareFill[1] = GL_Vec2{1.0f, 0.0f};
	verticesSquareFill[2] = GL_Vec2{0.0f, 1.0f};
	verticesSquareFill[3] = GL_Vec2{1.0f, 1.0f};
	glGenBuffers(1, &GLRenderer::BufferSquareFill);
	glBindBuffer(GL_ARRAY_BUFFER, GLRenderer::BufferSquareFill);
	glBufferData(
		GL_ARRAY_BUFFER, sizeof(verticesSquareFill), verticesSquareFill, GL_STATIC_DRAW);
	CHECK_GL();

	// Filled Circle
	verticesCircleFill[0] = GL_Vec3{0.0f, 0.0f, 0.0f};
	for (int i = 0; i < 361; i++) {
		verticesCircleFill[i + 1] =
			GL_Vec3{(float)cos(i * M_PI / 180.0f), (float)sin(i * M_PI / 180.0f), 0.0f};
	}
	glGenBuffers(1, &GLRenderer::BufferCircleFill);
	glBindBuffer(GL_ARRAY_BUFFER, GLRenderer::BufferCircleFill);
	glBufferData(
		GL_ARRAY_BUFFER, sizeof(verticesCircleFill), verticesCircleFill, GL_STATIC_DRAW);
	CHECK_GL();

	// Stroke Circle
	for (int i = 0; i < 361; i++) {
		verticesCircleStroke[i] =
			GL_Vec3{(float)cos(i * M_PI / 180.0f), (float)sin(i * M_PI / 180.0f), 0.0f};
		GL_CircleUnit[i] = GL_Vec2{verticesCircleStroke[i].x, verticesCircleStroke[i].y};
	}
	glGenBuffers(1, &GLRenderer::BufferCircleStroke);
	glBindBuffer(GL_ARRAY_BUFFER, GLRenderer::BufferCircleStroke);
	glBufferData(GL_ARRAY_BUFFER,
		sizeof(verticesCircleStroke),
		verticesCircleStroke,
		GL_STATIC_DRAW);
	CHECK_GL();

	// Reset buffer
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}
void GL_SetTextureWrap(GL_TextureData* textureData,
	GLenum wrapS,
	GLenum wrapT = 0,
	GLenum binding = GL_TEXTURE_BINDING_2D) {
	if (!wrapT) {
		wrapT = wrapS;
	}

	GLint bound;
	glGetIntegerv(binding, &bound);
	glBindTexture(textureData->TextureTarget, GLRenderer::GetTextureID(textureData));

	glTexParameteri(textureData->TextureTarget, GL_TEXTURE_WRAP_S, wrapS);
	glTexParameteri(textureData->TextureTarget, GL_TEXTURE_WRAP_T, wrapT);

#ifdef GL_HAVE_YUV
	if (textureData->YUV) {
		glBindTexture(textureData->TextureTarget, textureData->TextureU);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_WRAP_S, wrapS);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_WRAP_T, wrapT);

		glBindTexture(textureData->TextureTarget, textureData->TextureV);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_WRAP_S, wrapS);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_WRAP_T, wrapT);
	}
#endif

	glBindTexture(textureData->TextureTarget, bound);
}
#ifdef GL_SUPPORTS_MULTISAMPLING
void GL_BlitMultisampledTexture(Texture* texture) {
	GL_TextureData* textureData = (GL_TextureData*)texture->DriverData;
	glBindFramebuffer(GL_READ_FRAMEBUFFER, textureData->FBO);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, textureData->NonMultisampledFBO);
	glBlitFramebuffer(0,
		0,
		texture->Width,
		texture->Height,
		0,
		0,
		texture->Width,
		texture->Height,
		GL_COLOR_BUFFER_BIT,
		GL_NEAREST);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
#endif
void GL_BindTexture(Texture* texture, GLenum wrapS = 0, GLenum wrapT = 0) {
	// Do texture (re-)binding if necessary
	if (GL_LastTexture == texture) {
		return;
	}

	GL_TextureData* textureData = nullptr;
	if (texture) {
		textureData = (GL_TextureData*)texture->DriverData;
	}

	GLShader* shader = GLRenderer::CurrentShader;

	GLRenderer::SetTextureUnit(shader->GetTextureUnit(shader->LocTexture));

	if (textureData) {
#ifdef GL_SUPPORTS_MULTISAMPLING
		if (textureData->Multisampled) {
			GL_BlitMultisampledTexture(texture);
		}
#endif

		glBindTexture(GL_TEXTURE_2D, GLRenderer::GetTextureID(textureData));

		if (!textureData->Accessed) {
			// GL_REPEAT is the default
			if (wrapS && wrapS != GL_REPEAT) {
				GL_SetTextureWrap(textureData, wrapS, wrapT);
			}

			textureData->Accessed = true;
		}
	}
	else {
		glBindTexture(GL_TEXTURE_2D, 0);
	}

	GL_LastTexture = texture;
}
void GL_PreparePaletteShaderTextures(GLShader* shader) {
	if (shader->LocPaletteTexture != -1) {
		int textureID = GL_PaletteTexture ? GL_PaletteTexture->TextureID : 0;

		shader->SetUniformTexture(shader->LocPaletteTexture, textureID);
	}

	if (shader->LocPaletteIndexTexture != -1) {
		int textureID = GL_PaletteIndexTexture ? GL_PaletteIndexTexture->TextureID : 0;

		shader->SetUniformTexture(shader->LocPaletteIndexTexture, textureID);
	}
}
void GL_PreparePaletteShader(GLShader* shader, Texture* texture, int paletteID) {
	GL_PreparePaletteShaderTextures(shader);

	if (shader->LocPaletteID != -1) {
		glUniform1i(shader->LocPaletteID, paletteID);
	}

	if (shader->LocNumTexturePaletteIndices != -1) {
		if (texture && texture->Format == TextureFormat_INDEXED) {
			glUniform1i(shader->LocNumTexturePaletteIndices, texture->NumPaletteColors);
		}
		else {
			glUniform1i(shader->LocNumTexturePaletteIndices, 0);
		}
	}
}
void GL_SetShader(GLShader* shader) {
	if (shader == nullptr) {
		return;
	}

	GLShader* currentShader = GLRenderer::CurrentShader;
	if (currentShader == shader) {
		return;
	}
	else if (currentShader != nullptr) {
		if (currentShader->LocPosition != -1) {
			glDisableVertexAttribArray(currentShader->LocPosition);
		}
		if (currentShader->LocTexCoord != -1) {
			glDisableVertexAttribArray(currentShader->LocTexCoord);
		}
		if (currentShader->LocVaryingColor != -1) {
			glDisableVertexAttribArray(currentShader->LocVaryingColor);
		}
	}

	GLRenderer::CurrentShader = shader;
	shader->Use();

	if (shader->LocPosition != -1) {
		glEnableVertexAttribArray(shader->LocPosition);
	}
	if (shader->LocTexCoord != -1) {
		glEnableVertexAttribArray(shader->LocTexCoord);
	}
	if (shader->LocVaryingColor != -1) {
		glEnableVertexAttribArray(shader->LocVaryingColor);
	}

	GLRenderer::SetTextureUnit(shader->GetTextureUnit(shader->LocTexture));
}
GLShader* GL_GetUserShader() {
	return (GLShader*)Graphics::CurrentShader;
}
bool GL_UserShaderActive() {
	return GL_GetUserShader() != nullptr;
}
void GL_SetShapeShader(Uint32 features) {
	if (!GL_UserShaderActive()) {
		GL_SetShader(GLRenderer::ShaderShape->Get(features));
	}
}
static bool GL_InvertDestBlend = false;
void GL_PrepareShader(Texture* texture, int paletteID = 0, bool useVertexColors = false) {
	Uint32 features = 0;

#ifdef GL_HAVE_YUV
	bool isYUV = false;
#endif

	if (texture) {
#ifdef GL_HAVE_YUV
		GL_TextureData* textureData = (GL_TextureData*)texture->DriverData;
		if (textureData && textureData->YUV) {
			GLShader* shader = GLRenderer::ShaderYUV;
			if (shader) {
				GL_SetShader(shader);

				shader->SetUniformTexture(
					shader->LocTexture, textureData->TextureID);
				shader->SetUniformTexture(
					shader->LocTextureU, textureData->TextureU);
				shader->SetUniformTexture(
					shader->LocTextureV, textureData->TextureV);

				isYUV = true;
			}
		}
		else
#endif
		{
			features |= SHADER_FEATURE_TEXTURE;

			if (texture->Format == TextureFormat_INDEXED && Graphics::UsePalettes) {
				features |= SHADER_FEATURE_PALETTE;
			}
		}

		if (GLRenderer::CurrentShader->LocTexCoord != -1) {
			GLint active;

			glGetVertexAttribiv(GLRenderer::CurrentShader->LocTexCoord,
				GL_VERTEX_ATTRIB_ARRAY_ENABLED,
				&active);
			if (!active) {
				glEnableVertexAttribArray(GLRenderer::CurrentShader->LocTexCoord);
			}
		}

		if (GLRenderer::CurrentShader->LocTextureSize != -1) {
			glUniform2f(GLRenderer::CurrentShader->LocTextureSize,
				texture->Width,
				texture->Height);
		}
	}
	else {
		if (GLRenderer::CurrentShader->LocTexCoord != -1) {
			glDisableVertexAttribArray(GLRenderer::CurrentShader->LocTexCoord);
		}
	}

#ifdef GL_HAVE_YUV
	if (isYUV) {
		return;
	}
#endif

	if (Graphics::TextureBlend || !texture) {
		features |= SHADER_FEATURE_BLENDING;
	}

	if (useVertexColors) {
		features |= SHADER_FEATURE_VERTEXCOLORS;
	}

	bool invertDest = CurrentFilter == Filter_INVERT && (Graphics::TintMode == TintMode_DST_NORMAL || Graphics::TintMode == TintMode_DST_BLEND);
	if (invertDest) {
		glBlendFuncSeparate(GL_ONE_MINUS_DST_COLOR, GL_ZERO, GL_ZERO, GL_ONE);
		GL_InvertDestBlend = true;
	}
	else if (GL_InvertDestBlend) {
		Graphics::SetBlendMode(Graphics::BlendMode);
		GL_InvertDestBlend = false;
	}

	if (CurrentFilter != Filter_NONE) {
		switch (CurrentFilter) {
		case Filter_BLACK_AND_WHITE:
			features |= SHADER_FEATURE_FILTER_BW;
			break;
		case Filter_INVERT:
			if (!invertDest) {
				features |= SHADER_FEATURE_FILTER_INVERT;
			}
			break;
		}
	}

	if (Graphics::UseTinting) {
		features |= SHADER_FEATURE_TINTING;

		Uint8 tintMode = Graphics::TintMode;
		if (tintMode == TintMode_DST_NORMAL || tintMode == TintMode_DST_BLEND) {
			features |= SHADER_FEATURE_TINT_DEST;
		}
		if (tintMode == TintMode_SRC_BLEND || tintMode == TintMode_DST_BLEND) {
			features |= SHADER_FEATURE_TINT_BLEND;
		}
	}

	if (Graphics::DotPatternX) {
		features |= SHADER_FEATURE_DOT_PATTERN_X;
	}
	if (Graphics::DotPatternY) {
		features |= SHADER_FEATURE_DOT_PATTERN_Y;
	}

	GL_MatchDraw = false;
	if (!GL_UserShaderActive()) {
		if (Graphics::BlendMode == BlendMode_MATCH_EQUAL) {
			features |= SHADER_FEATURE_MATCH_EQUAL;
			GL_MatchDraw = true;
		}
		else if (Graphics::BlendMode == BlendMode_MATCH_NOT_EQUAL) {
			features |= SHADER_FEATURE_MATCH_NOT_EQUAL;
			GL_MatchDraw = true;
		}
	}
	if (!GL_MatchDraw) {
		GL_ScreenTextureDirty = true;
	}

	GL_SetShapeShader(features);

	GLShader* shader = GLRenderer::CurrentShader;

	if (shader->LocCompareColor != -1) {
		Uint32 compare = Graphics::CompareColor;
		glUniform3f(shader->LocCompareColor, ((compare >> 16) & 0xFF) / 255.f, ((compare >> 8) & 0xFF) / 255.f, (compare & 0xFF) / 255.f);
	}

	if (Graphics::UsePalettes) {
		GL_PreparePaletteShader(shader, texture, paletteID);
	}

	if (Graphics::UseTinting && shader->LocTintMode != -1) {
		glUniform1i(shader->LocTintMode, Graphics::TintMode);
	}

	if (shader->LocDotPatternX != -1) {
		if (shader->CachedDotPatternX != Graphics::DotPatternX) {
			glUniform1i(shader->LocDotPatternX, Graphics::DotPatternX);
			shader->CachedDotPatternX = Graphics::DotPatternX;
		}
	}
	if (shader->LocDotPatternOffsetX != -1) {
		if (shader->CachedDotPatternOffsetX != Graphics::DotPatternOffsetX) {
			glUniform1i(shader->LocDotPatternOffsetX, Graphics::DotPatternOffsetX);
			shader->CachedDotPatternOffsetX = Graphics::DotPatternOffsetX;
		}
	}
	if (shader->LocDotPatternY != -1) {
		if (shader->CachedDotPatternY != Graphics::DotPatternY) {
			glUniform1i(shader->LocDotPatternY, Graphics::DotPatternY);
			shader->CachedDotPatternY = Graphics::DotPatternY;
		}
	}
	if (shader->LocDotPatternOffsetY != -1) {
		if (shader->CachedDotPatternOffsetY != Graphics::DotPatternOffsetY) {
			glUniform1i(shader->LocDotPatternOffsetY, Graphics::DotPatternOffsetY);
			shader->CachedDotPatternOffsetY = Graphics::DotPatternOffsetY;
		}
	}
}
void GL_SetTexture(Texture* texture, int paletteID = 0, bool useVertexColors = false) {
	GL_PrepareShader(texture, paletteID, useVertexColors);
	GL_BindTexture(texture);
}
void GL_SetProjectionMatrix(Matrix4x4* projMat) {
	if (!Matrix4x4::Equals(GLRenderer::CurrentShader->CachedProjectionMatrix, projMat)) {
		if (!GLRenderer::CurrentShader->CachedProjectionMatrix) {
			GLRenderer::CurrentShader->CachedProjectionMatrix = Matrix4x4::Create();
		}

		Matrix4x4::Copy(GLRenderer::CurrentShader->CachedProjectionMatrix, projMat);

		glUniformMatrix4fv(GLRenderer::CurrentShader->LocProjectionMatrix,
			1,
			false,
			GLRenderer::CurrentShader->CachedProjectionMatrix->Values);
	}
}
void GL_SetViewMatrix(Matrix4x4* viewMatrix) {
	if (!Matrix4x4::Equals(GLRenderer::CurrentShader->CachedViewMatrix, viewMatrix)) {
		if (!GLRenderer::CurrentShader->CachedViewMatrix) {
			GLRenderer::CurrentShader->CachedViewMatrix = Matrix4x4::Create();
		}

		Matrix4x4::Copy(GLRenderer::CurrentShader->CachedViewMatrix, viewMatrix);

		glUniformMatrix4fv(GLRenderer::CurrentShader->LocViewMatrix,
			1,
			false,
			GLRenderer::CurrentShader->CachedViewMatrix->Values);
	}
}
void GL_SetModelMatrix(Matrix4x4* modelMatrix) {
	if (!Matrix4x4::Equals(GLRenderer::CurrentShader->CachedModelMatrix, modelMatrix)) {
		if (!GLRenderer::CurrentShader->CachedModelMatrix) {
			GLRenderer::CurrentShader->CachedModelMatrix = Matrix4x4::Create();
		}

		Matrix4x4::Copy(GLRenderer::CurrentShader->CachedModelMatrix, modelMatrix);

		glUniformMatrix4fv(GLRenderer::CurrentShader->LocModelMatrix,
			1,
			false,
			GLRenderer::CurrentShader->CachedModelMatrix->Values);
	}
}
void GL_CheckPaletteUpdate() {
	if (!Graphics::UsePalettes) {
		return;
	}

	if (!(Graphics::PaletteUpdated || Graphics::PaletteIndexLinesUpdated)) {
		return;
	}

	if (GLRenderer::CurrentShader->LocPaletteTexture != -1 ||
		GLRenderer::CurrentShader->LocPaletteIndexTexture != -1) {
		bool updatedPalette = false;

		if (GLRenderer::CurrentShader->LocPaletteTexture != -1 &&
			Graphics::PaletteUpdated) {
			Graphics::UpdateGlobalPalette();
			Graphics::PaletteUpdated = false;
			updatedPalette = true;
		}

		if (GLRenderer::CurrentShader->LocPaletteIndexTexture != -1 &&
			Graphics::PaletteIndexLinesUpdated) {
			Graphics::UpdatePaletteIndexTable();
			Graphics::PaletteIndexLinesUpdated = false;
			updatedPalette = true;
		}

		if (updatedPalette) {
			GL_PreparePaletteShaderTextures(GLRenderer::CurrentShader);

			if (GL_LastTexture != nullptr) {
				GL_TextureData* textureData =
					(GL_TextureData*)GL_LastTexture->DriverData;

				glBindTexture(GL_TEXTURE_2D, textureData->TextureID);
			}
		}
	}
}
void GL_Predraw(Texture* texture, int paletteID = 0, bool useVertexColors = false) {
	GL_SetTexture(texture, paletteID, useVertexColors);
	GL_CheckPaletteUpdate();

	GLShader* shader = GLRenderer::CurrentShader;

	// Update colors if needed
	if (shader->LocColor != -1 &&
		memcmp(&shader->CachedBlendColors[0],
			&Graphics::BlendColors[0],
			sizeof(float) * 4)) {
		memcpy(&shader->CachedBlendColors[0], &Graphics::BlendColors[0], sizeof(float) * 4);

		glUniform4f(shader->LocColor,
			Graphics::BlendColors[0],
			Graphics::BlendColors[1],
			Graphics::BlendColors[2],
			Graphics::BlendColors[3]);
	}

	if (shader->LocTintColor != -1 &&
		memcmp(&shader->CachedTintColors[0], &Graphics::TintColors[0], sizeof(float) * 4)) {
		memcpy(&shader->CachedTintColors[0], &Graphics::TintColors[0], sizeof(float) * 4);

		glUniform4f(shader->LocTintColor,
			Graphics::TintColors[0],
			Graphics::TintColors[1],
			Graphics::TintColors[2],
			Graphics::TintColors[3]);
	}

	// Update matrices
	GL_SetProjectionMatrix(Scene::Views[Scene::ViewCurrent].ProjectionMatrix);
	GL_SetViewMatrix(Graphics::ViewMatrix);
	GL_SetModelMatrix(Graphics::ModelMatrix);

	// Prepare screen texture
	if (shader->LocScreenTexture != -1) {
		GLRenderer::SetTextureUnit(shader->GetTextureUnit(shader->LocScreenTexture));

		GL_PrepareScreenTexture(GL_MatchDraw);

		GL_LastTexture = nullptr;

		GLRenderer::SetTextureUnit(shader->GetTextureUnit(shader->LocTexture));
	}

	if (shader->LocScreenTextureSize != -1) {
		glUniform2f(shader->LocScreenTextureSize, GL_ScreenTextureWidth, GL_ScreenTextureHeight);
	}
}
void GL_SetSpriteData(Texture* texture, float sx, float sy, float sw, float sh) {
	GLShader* shader = GLRenderer::CurrentShader;

	if (shader->LocSpriteFrameCoords != -1) {
		glUniform2f(
			shader->LocSpriteFrameCoords, sx / texture->Width, sy / texture->Height);
	}

	if (shader->LocSpriteFrameSize != -1) {
		glUniform2f(shader->LocSpriteFrameSize, sw / texture->Width, sh / texture->Height);
	}
}
void GL_DrawTextureBuffered(GLuint buffer, int offset, int flip) {
	glBindBuffer(GL_ARRAY_BUFFER, buffer);
	glVertexAttribPointer(GLRenderer::CurrentShader->LocPosition,
		2,
		GL_FLOAT,
		GL_FALSE,
		sizeof(GL_AnimFrameVert),
		(void*)(uintptr_t)offset);
	glVertexAttribPointer(GLRenderer::CurrentShader->LocTexCoord,
		2,
		GL_FLOAT,
		GL_FALSE,
		sizeof(GL_AnimFrameVert),
		(void*)((uintptr_t)offset + 8));

	glDrawArrays(GL_TRIANGLE_STRIP, flip << 2, 4);
	CHECK_GL();
}
#define GL_SPRITE_UV_INSET 0.25f

void GL_DrawTexture(Texture* texture,
	float sx,
	float sy,
	float sw,
	float sh,
	float x,
	float y,
	float w,
	float h,
	int paletteID = 0,
	float inset = 0.0f) {
	GL_Predraw(texture, paletteID);

	GL_Vec2 v[4];
	v[0] = GL_Vec2{x, y};
	v[1] = GL_Vec2{x + w, y};
	v[2] = GL_Vec2{x, y + h};
	v[3] = GL_Vec2{x + w, y + h};
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(GLRenderer::CurrentShader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, v);

	GL_SetSpriteData(texture, sx, sy, sw, sh);

	GL_Vec2 v2[4];
	if (sx >= 0.0) {
		float u0 = (sx + inset) / texture->Width;
		float v0 = (sy + inset) / texture->Height;
		float u1 = (sx + sw - inset) / texture->Width;
		float v1 = (sy + sh - inset) / texture->Height;
		v2[0] = GL_Vec2{u0, v0};
		v2[1] = GL_Vec2{u1, v0};
		v2[2] = GL_Vec2{u0, v1};
		v2[3] = GL_Vec2{u1, v1};
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glVertexAttribPointer(
			GLRenderer::CurrentShader->LocTexCoord, 2, GL_FLOAT, GL_FALSE, 0, v2);
	}
	else {
		glBindBuffer(GL_ARRAY_BUFFER, GLRenderer::BufferSquareFill);
		glVertexAttribPointer(
			GLRenderer::CurrentShader->LocTexCoord, 2, GL_FLOAT, GL_FALSE, 0, 0);
	}

	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	CHECK_GL();
}

GLenum GL_GetBlendEquFromHatchEnum(int equ) {
	GLenum f[] = { GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN, GL_MAX};
	return f[equ];
}

GLenum GL_GetBlendFactorFromHatchEnum(int factor) {
	switch (factor) {
	case BlendFactor_ZERO:
		return GL_ZERO;
	case BlendFactor_ONE:
		return GL_ONE;
	case BlendFactor_SRC_COLOR:
		return GL_SRC_COLOR;
	case BlendFactor_INV_SRC_COLOR:
		return GL_ONE_MINUS_SRC_COLOR;
	case BlendFactor_SRC_ALPHA:
		return GL_SRC_ALPHA;
	case BlendFactor_INV_SRC_ALPHA:
		return GL_ONE_MINUS_SRC_ALPHA;
	case BlendFactor_DST_COLOR:
		return GL_DST_COLOR;
	case BlendFactor_INV_DST_COLOR:
		return GL_ONE_MINUS_DST_COLOR;
	case BlendFactor_DST_ALPHA:
		return GL_DST_ALPHA;
	case BlendFactor_INV_DST_ALPHA:
		return GL_ONE_MINUS_DST_ALPHA;
	}
	return 0;
}
void GL_SetBlendFuncByMode(int mode) {
	switch (mode) {
	case BlendMode_NORMAL:
		GLRenderer::SetBlendMode(BlendFactor_SRC_ALPHA,
			BlendFactor_INV_SRC_ALPHA,
			BlendFactor_ONE,
			BlendFactor_ONE);
		break;
	case BlendMode_ADD:
		GLRenderer::SetBlendMode(
			BlendFactor_SRC_ALPHA, BlendFactor_ONE, BlendFactor_ONE, BlendFactor_ONE);
		break;
	case BlendMode_MAX:
		GLRenderer::SetBlendMode(BlendFactor_SRC_ALPHA,
			BlendFactor_INV_SRC_COLOR,
			BlendFactor_ONE,
			BlendFactor_ONE);
		break;
	case BlendMode_SUBTRACT:
		GLRenderer::SetBlendMode(BlendFactor_ZERO,
			BlendFactor_INV_SRC_COLOR,
			BlendFactor_ONE,
			BlendFactor_ONE);
		break;
	default:
		GLRenderer::SetBlendMode(BlendFactor_SRC_ALPHA,
			BlendFactor_INV_SRC_ALPHA,
			BlendFactor_ONE,
			BlendFactor_ONE);
	}
}
void GL_ReallocVertexBuffer(GL_VertexBuffer* vtxbuf, Uint32 maxVertices) {
	vtxbuf->Capacity = maxVertices;

	if (vtxbuf->Faces == nullptr) {
		vtxbuf->Faces = new vector<GL_VertexBufferFace>();
	}

	if (vtxbuf->Entries == nullptr) {
		vtxbuf->Entries = new vector<GL_VertexBufferEntry*>();
		vtxbuf->Entries->push_back(nullptr);
	}

	for (size_t e = 0; e < vtxbuf->Entries->size(); e++) {
		GL_VertexBufferEntry* entries = (*vtxbuf->Entries)[e];
		if (vtxbuf->Entries == nullptr) {
			(*vtxbuf->Entries)[e] = (GL_VertexBufferEntry*)Memory::TrackedCalloc(
				"GL_VertexBuffer::Entries",
				maxVertices,
				sizeof(GL_VertexBufferEntry));
		}
		else {
			(*vtxbuf->Entries)[e] = (GL_VertexBufferEntry*)Memory::Realloc(
				entries, maxVertices * sizeof(GL_VertexBufferEntry));
		}
	}
}
float GL_ProjectPointDepth(VertexAttribute* vertex, Matrix4x4* projMatrix) {
	float* M = projMatrix->Values;
	float vecX = FP16_FROM(vertex->Position.X);
	float vecY = FP16_FROM(vertex->Position.Y);
	float vecZ = FP16_FROM(vertex->Position.Z);
	// float z = M[11] + (vecX * M[ 8]) + (vecY * M[ 9]) + (vecZ *
	// M[10]);
	float w = M[15] + (vecX * M[12]) + (vecY * M[13]) + (vecZ * M[14]);

	// FIXME: ouch
	return -w;
}
GLenum GL_GetPrimitiveType(Uint32 drawMode) {
	switch (drawMode & DrawMode_PrimitiveMask) {
	case DrawMode_POLYGONS:
		return GL_TRIANGLE_FAN;
	case DrawMode_LINES:
		return GL_LINE_LOOP;
	default:
		return GL_POINTS;
	}
}
void GL_PrepareVertexBufferUpdate(Scene3D* scene, VertexBuffer* vertexBuffer, Uint32 drawMode) {
	GL_VertexBuffer* driverData = (GL_VertexBuffer*)vertexBuffer->DriverData;
	if (driverData->Capacity != vertexBuffer->Capacity) {
		GL_ReallocVertexBuffer(driverData, vertexBuffer->Capacity);
	}

	bool sortFaces = false;

	// Get the vertices' start index
	Uint32 verticesStartIndex = 0;
	for (Uint32 f = 0; f < vertexBuffer->FaceCount; f++) {
		FaceInfo* face = &vertexBuffer->FaceInfoBuffer[f];

		if (Graphics::TextureBlend && (drawMode & DrawMode_DEPTH_TEST)) {
			if (face->Blend.Opacity != 0xFF &&
				!(face->Blend.Opacity == 0 &&
					face->Blend.Mode == BlendMode_NORMAL)) {
				sortFaces = true;
			}
		}

		face->VerticesStartIndex = verticesStartIndex;
		verticesStartIndex += face->NumVertices;
	}

	// Sort face infos by depth
	if (sortFaces) {
		Matrix4x4 matrix;
		Matrix4x4 projMat = scene->ProjectionMatrix;
		Matrix4x4::Multiply(&matrix, &scene->ViewMatrix, &projMat);

		// Get the face depth and average the Z coordinates of
		// the faces
		for (Uint32 f = 0; f < vertexBuffer->FaceCount; f++) {
			FaceInfo* face = &vertexBuffer->FaceInfoBuffer[f];
			VertexAttribute* vertex = &vertexBuffer->Vertices[face->VerticesStartIndex];
			float depth = GL_ProjectPointDepth(&vertex[0], &matrix);
			for (Uint32 i = 1; i < face->NumVertices; i++) {
				depth += GL_ProjectPointDepth(&vertex[i], &matrix);
			}
			face->Depth = (Sint64)((depth * 0x10000) / face->NumVertices);
		}

		qsort(vertexBuffer->FaceInfoBuffer,
			vertexBuffer->FaceCount,
			sizeof(FaceInfo),
			PolygonRenderer::FaceSortFunction);
	}
}
void GL_DeleteVertexIndexList(GL_VertexBuffer* driverData) {
	for (size_t i = 0; i < driverData->VertexIndexList.size(); i++) {
		delete driverData->VertexIndexList[i];
	}
	driverData->VertexIndexList.clear();
}
void GL_UpdateVertexBuffer(Scene3D* scene,
	VertexBuffer* vertexBuffer,
	Uint32 drawMode,
	bool useBatching) {
	GL_PrepareVertexBufferUpdate(scene, vertexBuffer, drawMode);

	GL_VertexBuffer* driverData = (GL_VertexBuffer*)vertexBuffer->DriverData;
	GL_VertexBufferEntry* data = (*driverData->Entries)[0];
	GL_VertexBufferEntry* entry = data;

	driverData->Faces->clear();

	Uint32 verticesStartIndex = 0;
	Uint32 dataSplit = 0;

	vector<Uint32>* vertexIndices = nullptr;

	if (useBatching) {
		driverData->UseVertexIndices = true;

		GL_DeleteVertexIndexList(driverData);

		vertexIndices = new vector<Uint32>();
		driverData->VertexIndexList.push_back(vertexIndices);
	}

	GL_VertexBufferFace lastFace = {0};
	bool hasLastFace = false;

	for (Uint32 f = 0; f < vertexBuffer->FaceCount; f++) {
		FaceInfo* face = &vertexBuffer->FaceInfoBuffer[f];
		Uint32 vertexCount = face->NumVertices;
		int opacity = face->Blend.Opacity;
		if (!Graphics::TextureBlend) {
			opacity = 0xFF;
		}
		else if (face->Blend.Mode == BlendMode_NORMAL && opacity == 0) {
			continue;
		}

		VertexAttribute* vertex = &vertexBuffer->Vertices[face->VerticesStartIndex];
		Uint32 faceDrawMode = face->DrawMode | drawMode;

		float rgba[4] = {1.0, 1.0, 1.0, opacity / 255.0f};

		if ((faceDrawMode & DrawMode_SMOOTH_LIGHTING) == 0) {
			Uint32 color = vertex->Color;
			if (faceDrawMode & DrawMode_FLAT_LIGHTING) {
				int averageNormalY = 0;
				for (Uint32 v = 0; v < vertexCount; v++) {
					averageNormalY += vertex[v].Normal.Y;
				}
				averageNormalY /= (int)vertexCount;

				color = PolygonRenderer::CalcLightingColor(scene, color, averageNormalY >> 8);
			}
			ColorUtils::SeparateRGB(color, rgba);
		}

		if (useBatching) {
			// Check if the faces need to be split into
			// separate batches
			for (Uint32 v = 0; v < vertexCount; v++) {
				if (verticesStartIndex + v > GL_VertexIndexBufferMaxElements) {
					dataSplit++;
					if (dataSplit >= driverData->Entries->size()) {
						data = (GL_VertexBufferEntry*)Memory::TrackedCalloc(
							"GL_VertexBuffer::Entries",
							driverData->Capacity,
							sizeof(GL_VertexBufferEntry));
						driverData->Entries->push_back(data);
					}
					else {
						data = (*driverData->Entries)[dataSplit];
					}
					entry = data;
					verticesStartIndex = 0;
					if (driverData->UseVertexIndices) {
						vertexIndices = new vector<Uint32>();
						driverData->VertexIndexList.push_back(
							vertexIndices);
					}
					break;
				}
			}
		}

		for (Uint32 v = 0; v < vertexCount; v++) {
			entry->X = FP16_FROM(vertex->Position.X);
			entry->Y = -FP16_FROM(vertex->Position.Y);
			entry->Z = -FP16_FROM(vertex->Position.Z);

			entry->NormalX = FP16_FROM(vertex->Normal.X);
			entry->NormalY = FP16_FROM(vertex->Normal.Y);
			entry->NormalZ = FP16_FROM(vertex->Normal.Z);

			entry->TextureU = FP16_FROM(vertex->UV.X);
			entry->TextureV = FP16_FROM(vertex->UV.Y);

			if (faceDrawMode & DrawMode_SMOOTH_LIGHTING) {
				ColorUtils::SeparateRGB(PolygonRenderer::CalcLightingColor(scene, vertex->Color, vertex->Normal.Y >> 8), rgba);
			}

			entry->ColorR = rgba[0];
			entry->ColorG = rgba[1];
			entry->ColorB = rgba[2];
			entry->ColorA = rgba[3];

			vertex++;
			entry++;
		}

		GL_VertexBufferFace glFace = {0};
		glFace.VertexIndex = verticesStartIndex;
		glFace.NumVertices = vertexCount;
		glFace.UseMaterial = face->UseMaterial;
		if (glFace.UseMaterial) {
			glFace.MaterialInfo = face->MaterialInfo;
		}
		glFace.Opacity = opacity;
		glFace.BlendMode = face->Blend.Mode;
		glFace.DrawFlags =
			faceDrawMode & (DrawMode_PrimitiveMask | DrawMode_TEXTURED | DrawMode_FOG);
		glFace.PrimitiveType = GL_GetPrimitiveType(faceDrawMode);
		glFace.UseCulling = face->CullMode != FaceCull_None;
		glFace.CullMode = face->CullMode == FaceCull_Front ? GL_FRONT : GL_BACK;
		glFace.Data = data;

		if (useBatching) {
			Uint32 vtxIdx = verticesStartIndex;

			// Check if the state is consistent between
			// every face If so, the drawing process can be
			// greatly simplified
			if (driverData->UseVertexIndices) {
				if (hasLastFace) {
					if (glFace.Opacity != lastFace.Opacity ||
						glFace.BlendMode != lastFace.BlendMode ||
						glFace.DrawFlags != lastFace.DrawFlags ||
						glFace.PrimitiveType != lastFace.PrimitiveType ||
						glFace.UseCulling != lastFace.UseCulling ||
						glFace.CullMode != lastFace.CullMode) {
						driverData->UseVertexIndices = false;
					}

					if (glFace.UseMaterial != lastFace.UseMaterial) {
						driverData->UseVertexIndices = false;
					}
					else if (memcmp(&glFace.MaterialInfo,
							 &lastFace.MaterialInfo,
							 sizeof(FaceMaterial))) {
						driverData->UseVertexIndices = false;
					}
				}

				lastFace = glFace;
				hasLastFace = true;
			}

			if (glFace.PrimitiveType == GL_TRIANGLE_FAN) {
				glFace.PrimitiveType = GL_TRIANGLES;
			}

			// Make a triangle strip
			if (vertexCount > 3) {
				glFace.NumVertices = 3;

				for (unsigned i = 0; i < vertexCount - 1; i += 2) {
					glFace.VertexIndices[0] = vtxIdx + i;
					glFace.VertexIndices[1] = vtxIdx + ((i + 1) % vertexCount);
					glFace.VertexIndices[2] = vtxIdx + ((i + 2) % vertexCount);

					vertexIndices->push_back(glFace.VertexIndices[0]);
					vertexIndices->push_back(glFace.VertexIndices[1]);
					vertexIndices->push_back(glFace.VertexIndices[2]);

					driverData->Faces->push_back(glFace);
				}
			}
			else {
				glFace.VertexIndices[0] = vtxIdx;
				glFace.VertexIndices[1] = vtxIdx + 1;
				glFace.VertexIndices[2] = vtxIdx + 2;

				vertexIndices->push_back(glFace.VertexIndices[0]);
				vertexIndices->push_back(glFace.VertexIndices[1]);
				vertexIndices->push_back(glFace.VertexIndices[2]);

				driverData->Faces->push_back(glFace);
			}
		}
		else {
			driverData->Faces->push_back(glFace);
		}

		verticesStartIndex += vertexCount;
	}
}
void GL_SetVertexAttribPointers(void* vertexAtrribs, bool checkActive) {
	GLShader* shader = GLRenderer::CurrentShader;

	size_t stride = sizeof(GL_VertexBufferEntry);

	GLint active;
	if (checkActive) {
		glGetVertexAttribiv(shader->LocPosition, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &active);
		if (!active) {
			glEnableVertexAttribArray(shader->LocPosition);
		}
	}
	glVertexAttribPointer(shader->LocPosition, 3, GL_FLOAT, GL_FALSE, stride, vertexAtrribs);

	if (shader->LocTexCoord != -1) {
		if (checkActive) {
			glGetVertexAttribiv(
				shader->LocTexCoord, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &active);
			if (!active) {
				glEnableVertexAttribArray(shader->LocTexCoord);
			}
		}
		glVertexAttribPointer(shader->LocTexCoord,
			2,
			GL_FLOAT,
			GL_FALSE,
			stride,
			(float*)vertexAtrribs + 3);
	}

	if (shader->LocVaryingColor != -1) {
		if (checkActive) {
			glGetVertexAttribiv(
				shader->LocVaryingColor, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &active);
			if (!active) {
				glEnableVertexAttribArray(shader->LocVaryingColor);
			}
		}

		glVertexAttribPointer(shader->LocVaryingColor,
			4,
			GL_FLOAT,
			GL_FALSE,
			stride,
			(float*)vertexAtrribs + 5);
	}

#if 0
	if (shader->LocNormal != -1) {
		if (checkActive) {
			glGetVertexAttribiv(
				shader->LocNormal, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &active);
			if (!active) {
				glEnableVertexAttribArray(shader->LocNormal);
			}
		}

		glVertexAttribPointer(
			shader->LocNormal, 3, GL_FLOAT, GL_FALSE, stride, (float*)vertexAtrribs + 9);
	}
#endif
}
#define SETSTATE_COMPARE_LAST(prop) \
	(!lastState || memcmp(&state.prop, &lastState->prop, sizeof(state.prop)))
#define SETSTATE_COMPARE_LAST_VAL(prop) (!lastState || state.prop != lastState->prop)
void GL_SetState(GL_State& state,
	GL_VertexBuffer* driverData,
	Matrix4x4* projMat,
	Matrix4x4* viewMat,
	Matrix4x4* modelMat,
	GL_State* lastState = NULL) {
	GL_ScreenTextureDirty = true;

	bool changeShader = false;
	if (GLRenderer::CurrentShader != state.Shader) {
		GL_SetShader(state.Shader);
		changeShader = true;
		GL_SetProjectionMatrix(projMat);
		GL_SetViewMatrix(viewMat);
		GL_SetModelMatrix(modelMat);
	}

	GLShader* shader = GLRenderer::CurrentShader;

	if (changeShader || SETSTATE_COMPARE_LAST_VAL(VertexAtrribs)) {
		GL_SetVertexAttribPointers(state.VertexAtrribs, false);
	}

	GL_BindTexture(state.TexturePtr, GL_REPEAT);

	if (state.UsePalette) {
		GL_CheckPaletteUpdate();
		GL_PreparePaletteShader(GLRenderer::CurrentShader, state.TexturePtr, Graphics::UsePaletteIndexLines ? PALETTE_INDEX_TABLE_ID : 0);
	}

	if (shader->LocColor != -1 && changeShader) {
		glUniform4f(shader->LocColor,
			Graphics::BlendColors[0],
			Graphics::BlendColors[1],
			Graphics::BlendColors[2],
			Graphics::BlendColors[3]);
	}

	if (shader->LocDiffuseColor != -1 &&
		(changeShader || SETSTATE_COMPARE_LAST(DiffuseColor))) {
		glUniform4f(shader->LocDiffuseColor,
			state.DiffuseColor[0],
			state.DiffuseColor[1],
			state.DiffuseColor[2],
			state.DiffuseColor[3]);
	}
	if (shader->LocSpecularColor != -1 &&
		(changeShader || SETSTATE_COMPARE_LAST(SpecularColor))) {
		glUniform4f(shader->LocSpecularColor,
			state.SpecularColor[0],
			state.SpecularColor[1],
			state.SpecularColor[2],
			state.SpecularColor[3]);
	}
	if (shader->LocAmbientColor != -1 &&
		(changeShader || SETSTATE_COMPARE_LAST(AmbientColor))) {
		glUniform4f(shader->LocAmbientColor,
			state.AmbientColor[0],
			state.AmbientColor[1],
			state.AmbientColor[2],
			state.AmbientColor[3]);
	}

	if (SETSTATE_COMPARE_LAST_VAL(CullFace)) {
		if (state.CullFace) {
			glEnable(GL_CULL_FACE);
		}
		else {
			glDisable(GL_CULL_FACE);
		}
	}

	if (SETSTATE_COMPARE_LAST_VAL(WindingOrder)) {
		glFrontFace(state.WindingOrder);
	}

	if (SETSTATE_COMPARE_LAST_VAL(DepthMask)) {
		glDepthMask(state.DepthMask);
	}

	if (SETSTATE_COMPARE_LAST_VAL(BlendMode)) {
		GL_SetBlendFuncByMode(state.BlendMode);
	}

	if (state.DrawFlags & DrawMode_FOG) {
		if (changeShader || SETSTATE_COMPARE_LAST(FogColor)) {
			glUniform4f(shader->LocFogColor,
				state.FogColor[0],
				state.FogColor[1],
				state.FogColor[2],
				state.FogColor[3]);
		}

		if (shader->LocFogLinearStart != -1 &&
			(changeShader || SETSTATE_COMPARE_LAST_VAL(FogParams[0]))) {
			glUniform1f(shader->LocFogLinearStart, state.FogParams[0]);
		}
		if (shader->LocFogLinearEnd != -1 &&
			(changeShader || SETSTATE_COMPARE_LAST_VAL(FogParams[1]))) {
			glUniform1f(shader->LocFogLinearEnd, state.FogParams[1]);
		}
		if (shader->LocFogDensity != -1 &&
			(changeShader || SETSTATE_COMPARE_LAST_VAL(FogParams[2]))) {
			glUniform1f(shader->LocFogDensity, state.FogParams[2]);
		}
		if (shader->LocFogSmoothness != -1 &&
			(changeShader || SETSTATE_COMPARE_LAST_VAL(FogParams[3]))) {
			glUniform1f(shader->LocFogSmoothness, state.FogParams[3]);
		}
	}
}
#undef SETSTATE_COMPARE_LAST
#undef SETSTATE_COMPARE_LAST_VAL
void GL_UpdateStateFromFace(GL_State& state,
	GL_VertexBufferFace& face,
	Scene3D* scene,
	GLenum cullWindingOrder) {
	state.UseMaterial = false;
	state.UseTexture = false;
	state.UsePalette = false;

	if (face.UseMaterial) {
		state.UseMaterial = true;

		state.DiffuseColor[0] = (float)face.MaterialInfo.Diffuse[0] / 0x100;
		state.DiffuseColor[1] = (float)face.MaterialInfo.Diffuse[1] / 0x100;
		state.DiffuseColor[2] = (float)face.MaterialInfo.Diffuse[2] / 0x100;
		state.DiffuseColor[3] = (float)face.MaterialInfo.Diffuse[3] / 0x100;

		state.SpecularColor[0] = (float)face.MaterialInfo.Specular[0] / 0x100;
		state.SpecularColor[1] = (float)face.MaterialInfo.Specular[1] / 0x100;
		state.SpecularColor[2] = (float)face.MaterialInfo.Specular[2] / 0x100;
		state.SpecularColor[3] = (float)face.MaterialInfo.Specular[3] / 0x100;

		state.AmbientColor[0] = (float)face.MaterialInfo.Ambient[0] / 0x100;
		state.AmbientColor[1] = (float)face.MaterialInfo.Ambient[1] / 0x100;
		state.AmbientColor[2] = (float)face.MaterialInfo.Ambient[2] / 0x100;
		state.AmbientColor[3] = (float)face.MaterialInfo.Ambient[3] / 0x100;

		if (face.DrawFlags & DrawMode_TEXTURED) {
			state.TexturePtr = (Texture*)face.MaterialInfo.Texture;
			state.UseTexture = state.TexturePtr != nullptr;
			state.UsePalette = state.UseTexture && Graphics::UsePalettes &&
				state.TexturePtr->Format == TextureFormat_INDEXED;
		}
	}
	else {
		state.DiffuseColor[0] = state.DiffuseColor[1] = state.DiffuseColor[2] =
			state.DiffuseColor[3] = 1.0f;

		state.SpecularColor[0] = state.SpecularColor[1] = state.SpecularColor[2] =
			state.SpecularColor[3] = 1.0f;

		state.AmbientColor[0] = state.AmbientColor[1] = state.AmbientColor[2] =
			state.AmbientColor[3] = 1.0f;
	}

	if (!state.UseTexture) {
		state.TexturePtr = nullptr;
	}

	Uint32 shaderFeatures = SHADER_FEATURE_MATERIALS | SHADER_FEATURE_VERTEXCOLORS;
	if (state.UseTexture) {
		shaderFeatures |= SHADER_FEATURE_TEXTURE;
	}
	if (state.UsePalette) {
		shaderFeatures |= SHADER_FEATURE_PALETTE;
	}

	if (face.DrawFlags & DrawMode_FOG) {
		if (scene->Fog.Equation == FogEquation_Exp) {
			shaderFeatures |= SHADER_FEATURE_FOG_EXP;
		}
		else {
			shaderFeatures |= SHADER_FEATURE_FOG_LINEAR;
		}

		state.FogMode = scene->Fog.Equation;

		state.FogColor[0] = scene->Fog.Color.R;
		state.FogColor[1] = scene->Fog.Color.G;
		state.FogColor[2] = scene->Fog.Color.B;
		state.FogColor[3] = 1.0f;

		state.FogParams[0] = scene->Fog.Start;
		state.FogParams[1] = scene->Fog.End;
		state.FogParams[2] = scene->Fog.Density * scene->Fog.Density;
		state.FogParams[3] = scene->Fog.Smoothness;
	}

	state.Shader = GLRenderer::ShaderShape->Get(shaderFeatures);

	if (face.UseCulling) {
		state.CullFace = true;
		state.WindingOrder = cullWindingOrder;
	}
	else {
		state.CullFace = false;
		state.WindingOrder = GL_CCW;
	}

	state.CullMode = face.CullMode;
	state.DepthMask = face.Opacity == 0xFF ? GL_TRUE : GL_FALSE;
	state.BlendMode = face.BlendMode;
	state.DrawFlags = face.DrawFlags;
	state.PrimitiveType = face.PrimitiveType;
	state.VertexAtrribs = face.Data;
}
void GL_DrawBatchedScene3D(GL_VertexBuffer* driverData,
	vector<Uint32>* vertexIndices,
	GLenum primitiveType,
	bool remakeVtxIdxBuf) {
	size_t numIndices = vertexIndices->size();

	size_t capacity = numIndices * GL_VertexIndexBufferStride;
	if (driverData->VertexIndexBuffer == nullptr) {
		driverData->VertexIndexBuffer = (void*)Memory::TrackedMalloc("GL_DrawBatchedScene3D.driverData.VertexIndexBuffer", capacity);
		driverData->VertexIndexBufferCapacity = capacity;
		remakeVtxIdxBuf = true;
	}
	else if (capacity > driverData->VertexIndexBufferCapacity) {
		driverData->VertexIndexBuffer =
			(void*)Memory::Realloc(driverData->VertexIndexBuffer, capacity);
		driverData->VertexIndexBufferCapacity = capacity;
		remakeVtxIdxBuf = true;
	}

	// This can take enough time to matter with buffers that have a
	// lot of vertices, so this is only done when needed.
	if (remakeVtxIdxBuf) {
		if (GL_VertexIndexBufferFormat == GL_UNSIGNED_BYTE) {
			Uint8* buf = (Uint8*)driverData->VertexIndexBuffer;
			for (size_t i = 0; i < numIndices; i++) {
				buf[i] = (*vertexIndices)[i];
			}
		}
		else if (GL_VertexIndexBufferFormat == GL_UNSIGNED_SHORT) {
			Uint16* buf = (Uint16*)driverData->VertexIndexBuffer;
			for (size_t i = 0; i < numIndices; i++) {
				buf[i] = (*vertexIndices)[i];
			}
		}
		else {
			memcpy(driverData->VertexIndexBuffer,
				vertexIndices->data(),
				sizeof(Uint32) * numIndices);
		}
	}

	glDrawElements(primitiveType,
		numIndices,
		GL_VertexIndexBufferFormat,
		(const void*)driverData->VertexIndexBuffer);
	CHECK_GL();
}
PolygonRenderer* GL_GetPolygonRenderer() {
	if (!polyRenderer.SetBuffers()) {
		return nullptr;
	}

	polyRenderer.DrawMode = polyRenderer.ScenePtr ? polyRenderer.ScenePtr->DrawMode : 0;
	if (polyRenderer.ScenePtr != nullptr) {
		polyRenderer.FaceCullMode = polyRenderer.ScenePtr->FaceCullMode;
	}
	else {
		polyRenderer.FaceCullMode = FaceCull_None;
	}
	polyRenderer.CurrentColor = ColorUtils::ToRGBA(Graphics::BlendColors);

	GL_VertexBuffer* driverData = (GL_VertexBuffer*)polyRenderer.VertexBuf->DriverData;
	driverData->Changed = true;

	return &polyRenderer;
}

// Initialization and disposal functions
void GLRenderer::Init() {
	Graphics::SupportsShaders = true;
	Graphics::SupportsBatching = true;
	Graphics::PreferredPixelFormat = PixelFormat_RGBA8888;
	Graphics::TextureFormat = TextureFormat_RGBA8888;

	Log::Print(Log::LOG_INFO, "Renderer: OpenGL");

	Context = SDL_GL_CreateContext(Application::Window);
	CHECK_GL();
	if (!Context) {
		Error::Fatal("Could not create OpenGL context: %s", SDL_GetError());
	}

#ifdef USING_GLEW
	glewExperimental = GL_TRUE;
	GLenum res = glewInit();
	if (res != GLEW_OK && res != GLEW_ERROR_NO_GLX_DISPLAY) {
		SDL_GL_DeleteContext(Context);
		Context = NULL;

		Error::Fatal("Could not create GLEW context: %s", glewGetErrorString(res));
	}
#endif

	GLRenderer::SetVSync(Graphics::VsyncEnabled);

	int maxTextureSize;
	int maxTextureImageUnits;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
	glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &maxTextureImageUnits);

	Graphics::MaxTextureWidth = maxTextureSize;
	Graphics::MaxTextureHeight = maxTextureSize;
	Graphics::MaxTextureUnits = maxTextureImageUnits;

	int w, h, ww, wh;
	SDL_GL_GetDrawableSize(Application::Window, &w, &h);
	SDL_GetWindowSize(Application::Window, &ww, &wh);

	RetinaScale = 1.0;
	if (h > wh) {
		RetinaScale = h / wh;
	}

	Log::Print(Log::LOG_INFO, "OpenGL Version: %s", glGetString(GL_VERSION));
	Log::Print(Log::LOG_INFO, "GLSL Version: %s", glGetString(GL_SHADING_LANGUAGE_VERSION));
	Log::Print(Log::LOG_INFO,
		"Graphics Card: %s %s",
		glGetString(GL_VENDOR),
		glGetString(GL_RENDERER));
	Log::Print(Log::LOG_INFO, "Drawable Size: %d x %d", w, h);

	if (Application::Platform == Platforms::iOS ||
		Application::Platform == Platforms::Android) {
		UseDepthTesting = false;
	}

	// Enable/Disable GL features
	glEnable(GL_BLEND);
	GLRenderer::SetDepthTesting(Graphics::UseDepthTesting);
	glDepthMask(GL_TRUE);

#ifdef GL_SUPPORTS_MULTISAMPLING
	if (Graphics::MultisamplingEnabled) {
		glEnable(GL_MULTISAMPLE);
	}
#endif

	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
	glDepthFunc(GL_LEQUAL);

	glDisable(GL_STENCIL_TEST);
	glStencilMask(0xFF);

#ifdef GL_SUPPORTS_SMOOTHING
	glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);
	glHint(GL_POLYGON_SMOOTH_HINT, GL_NICEST);
#endif

#ifdef USE_USHORT_VTXBUFFER
	GL_VertexIndexBufferFormat = GL_UNSIGNED_SHORT;
	GL_VertexIndexBufferMaxElements = 0xFFFF;
	GL_VertexIndexBufferStride = sizeof(Uint16);
#else
	if (Application::Platform == Platforms::iOS ||
		Application::Platform == Platforms::Android) {
		GL_VertexIndexBufferFormat = GL_UNSIGNED_SHORT;
		GL_VertexIndexBufferMaxElements = 0xFFFF;
		GL_VertexIndexBufferStride = sizeof(Uint16);
	}
	else {
		GL_VertexIndexBufferFormat = GL_UNSIGNED_INT;
		GL_VertexIndexBufferMaxElements = 0xFFFFFFFF;
		GL_VertexIndexBufferStride = sizeof(Uint32);
	}
#endif

	GL_MakeShaders();
	GL_MakeShapeBuffers();

	GL_SetShader(ShaderShape->Get());
	glEnableVertexAttribArray(GLRenderer::CurrentShader->LocPosition);

	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &DefaultFramebuffer);
#ifdef GL_SUPPORTS_RENDERBUFFER
	glGetIntegerv(GL_RENDERBUFFER_BINDING, &DefaultRenderbuffer);
#endif

	Log::Print(Log::LOG_INFO, "Default Framebuffer: %d", DefaultFramebuffer);
	Log::Print(Log::LOG_INFO, "Default Renderbuffer: %d", DefaultRenderbuffer);

	glClearColor(0.0, 0.0, 0.0, 0.0);
	glClearStencil(0);
}
Uint32 GLRenderer::GetWindowFlags() {
#ifndef MACOSX
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);

	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

#ifdef GL_SUPPORTS_MULTISAMPLING
	if (Graphics::MultisamplingEnabled) {
		SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
		SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, Graphics::MultisamplingEnabled);
	}
#endif

	if (Application::Platform == Platforms::iOS) {
		SDL_GL_SetAttribute(SDL_GL_RETAINED_BACKING, 0);
	}

	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

#ifdef GL_SUPPORTS_MULTISAMPLING
	if (Graphics::MultisamplingEnabled) {
		SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
		SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, Graphics::MultisamplingEnabled);
	}
#endif

	return SDL_WINDOW_OPENGL;
}
void GLRenderer::SetVSync(bool enabled) {
	if (enabled) {
		if (SDL_GL_SetSwapInterval(1) < 0) {
			Log::Print(Log::LOG_WARN, "Could not enable V-Sync: %s", SDL_GetError());
			enabled = false;
		}
	}
	else if (SDL_GL_SetSwapInterval(0) < 0) {
		Log::Print(Log::LOG_WARN, "Could not disable V-Sync: %s", SDL_GetError());
	}
	Graphics::VsyncEnabled = enabled;
}
void GLRenderer::SetGraphicsFunctions() {
	Graphics::PixelOffset = 0.0f;

	Graphics::Internal.Init = GLRenderer::Init;
	Graphics::Internal.GetWindowFlags = GLRenderer::GetWindowFlags;
	Graphics::Internal.SetVSync = GLRenderer::SetVSync;
	Graphics::Internal.Dispose = GLRenderer::Dispose;

	// Texture management functions
	Graphics::Internal.CreateTexture = GLRenderer::CreateTexture;
	Graphics::Internal.ReinitializeTexture = GLRenderer::ReinitializeTexture;
	Graphics::Internal.LockTexture = GLRenderer::LockTexture;
	Graphics::Internal.UpdateTexture = GLRenderer::UpdateTexture;
	Graphics::Internal.UpdateYUVTexture = GLRenderer::UpdateTextureYUV;
	Graphics::Internal.CopyTexturePixels = GLRenderer::CopyTexturePixels;
	Graphics::Internal.SetTextureMinFilter = GLRenderer::SetTextureMinFilter;
	Graphics::Internal.SetTextureMagFilter = GLRenderer::SetTextureMagFilter;
	Graphics::Internal.UnlockTexture = GLRenderer::UnlockTexture;
	Graphics::Internal.DisposeTexture = GLRenderer::DisposeTexture;

	// Viewport and view-related functions
	Graphics::Internal.SetRenderTarget = GLRenderer::SetRenderTarget;
	Graphics::Internal.ReadFramebuffer = GLRenderer::ReadFramebuffer;
	Graphics::Internal.UpdateWindowSize = GLRenderer::UpdateWindowSize;
	Graphics::Internal.UpdateViewport = GLRenderer::UpdateViewport;
	Graphics::Internal.UpdateClipRect = GLRenderer::UpdateClipRect;
	Graphics::Internal.UpdateOrtho = GLRenderer::UpdateOrtho;
	Graphics::Internal.UpdatePerspective = GLRenderer::UpdatePerspective;
	Graphics::Internal.UpdateProjectionMatrix = GLRenderer::UpdateProjectionMatrix;
	Graphics::Internal.MakePerspectiveMatrix = GLRenderer::MakePerspectiveMatrix;

	// Shader-related functions
	Graphics::Internal.CreateShader = GLRenderer::CreateShader;
	Graphics::Internal.SetUserShader = GLRenderer::SetUserShader;

	// Filter-related functions
	Graphics::Internal.SetFilter = GLRenderer::SetFilter;

	// Palette-related funcrions
	Graphics::Internal.UpdateGlobalPalette = GLRenderer::UpdateGlobalPalette;
	Graphics::Internal.UpdatePaletteIndexTable = GLRenderer::UpdatePaletteIndexTable;

	// These guys
	Graphics::Internal.Clear = GLRenderer::Clear;
	Graphics::Internal.Present = GLRenderer::Present;

	// Draw mode setting functions
	Graphics::Internal.SetBlendColor = GLRenderer::SetBlendColor;
	Graphics::Internal.SetBlendMode = GLRenderer::SetBlendMode;
	Graphics::Internal.SetBlendEquation = GLRenderer::SetBlendEquation;
	Graphics::Internal.SetTintColor = GLRenderer::SetTintColor;
	Graphics::Internal.SetTintMode = GLRenderer::SetTintMode;
	Graphics::Internal.SetTintEnabled = GLRenderer::SetTintEnabled;
	Graphics::Internal.SetLineWidth = GLRenderer::SetLineWidth;

	// Stencil functions
	Graphics::Internal.SetStencilEnabled = GLRenderer::SetStencilEnabled;
	Graphics::Internal.SetStencilTestFunc = GLRenderer::SetStencilTestFunc;
	Graphics::Internal.SetStencilPassFunc = GLRenderer::SetStencilPassFunc;
	Graphics::Internal.SetStencilFailFunc = GLRenderer::SetStencilFailFunc;
	Graphics::Internal.SetStencilValue = GLRenderer::SetStencilValue;
	Graphics::Internal.SetStencilMask = GLRenderer::SetStencilMask;
	Graphics::Internal.ClearStencil = GLRenderer::ClearStencil;

	// Primitive drawing functions
	Graphics::Internal.StrokeLine = GLRenderer::StrokeLine;
	Graphics::Internal.StrokeCircle = GLRenderer::StrokeCircle;
	Graphics::Internal.StrokeEllipse = GLRenderer::StrokeEllipse;
	Graphics::Internal.StrokeRectangle = GLRenderer::StrokeRectangle;
	Graphics::Internal.FillCircle = GLRenderer::FillCircle;
	Graphics::Internal.FillEllipse = GLRenderer::FillEllipse;
	Graphics::Internal.FillRectangle = GLRenderer::FillRectangle;
	Graphics::Internal.FillTriangle = GLRenderer::FillTriangle;
	Graphics::Internal.FillTriangleBlend = GLRenderer::FillTriangleBlend;
	Graphics::Internal.FillQuad = GLRenderer::FillQuad;
	Graphics::Internal.FillQuadBlend = GLRenderer::FillQuadBlend;
	Graphics::Internal.DrawTriangle = GLRenderer::DrawTriangle;
	Graphics::Internal.DrawQuad = GLRenderer::DrawQuad;

	// Texture drawing functions
	Graphics::Internal.DrawTexture = GLRenderer::DrawTexture;
	Graphics::Internal.DrawSprite = GLRenderer::DrawSprite;
	Graphics::Internal.DrawSpritePart = GLRenderer::DrawSpritePart;

	// Texture batching functions
	Graphics::Internal.BeginTextureBatching = GLRenderer::BeginTextureBatching;
	Graphics::Internal.BatchRectangleFill = GLRenderer::BatchRectangleFill;
	Graphics::Internal.BatchSprite = GLRenderer::BatchSprite;
	Graphics::Internal.BatchSpritePart = GLRenderer::BatchSpritePart;
	Graphics::Internal.FinishTextureBatching = GLRenderer::FinishTextureBatching;

	// 3D drawing functions
	Graphics::Internal.DrawPolygon3D = GLRenderer::DrawPolygon3D;
	Graphics::Internal.DrawSceneLayer3D = GLRenderer::DrawSceneLayer3D;
	Graphics::Internal.DrawModel = GLRenderer::DrawModel;
	Graphics::Internal.DrawModelSkinned = GLRenderer::DrawModelSkinned;
	Graphics::Internal.DrawVertexBuffer = GLRenderer::DrawVertexBuffer;
	Graphics::Internal.BindVertexBuffer = GLRenderer::BindVertexBuffer;
	Graphics::Internal.UnbindVertexBuffer = GLRenderer::UnbindVertexBuffer;
	Graphics::Internal.ClearScene3D = GLRenderer::ClearScene3D;
	Graphics::Internal.DrawScene3D = GLRenderer::DrawScene3D;

	// Buffer functions
	Graphics::Internal.CreateVertexBuffer = GLRenderer::CreateVertexBuffer;
	Graphics::Internal.DeleteVertexBuffer = GLRenderer::DeleteVertexBuffer;
	Graphics::Internal.MakeFrameBufferID = GLRenderer::MakeFrameBufferID;
	Graphics::Internal.DeleteFrameBufferID = GLRenderer::DeleteFrameBufferID;

	// Layer batching functions
	Graphics::Internal.DrawBufferedTileLayer = GLRenderer::DrawBufferedTileLayer;
	Graphics::Internal.MakeLayerTileBuffers = GLRenderer::MakeLayerTileBuffers;
	Graphics::Internal.DeleteLayerTileBuffers = GLRenderer::DeleteLayerTileBuffers;
	Graphics::Internal.RefreshTileBuffersForTileset = GLRenderer::RefreshTileBuffersForTileset;
	Graphics::Internal.DeleteTileBuffersForTileset = GLRenderer::DeleteTileBuffersForTileset;
	Graphics::Internal.UpdateBufferedLayerTile = GLRenderer::UpdateBufferedLayerTile;
	Graphics::Internal.RefreshLayerTileAnimations = GLRenderer::RefreshLayerTileAnimations;

	Graphics::Internal.SetDepthTesting = GLRenderer::SetDepthTesting;
}
void GLRenderer::Dispose() {
	if (!Context) {
		return;
	}

	glDeleteBuffers(1, &BufferCircleFill);
	glDeleteBuffers(1, &BufferCircleStroke);
	glDeleteBuffers(1, &BufferSquareFill);

	GL_ScreenTexture = nullptr;

	delete ShaderShape;
#ifdef GL_HAVE_YUV
	delete ShaderYUV;
#endif

	SDL_GL_DeleteContext(Context);
	Context = NULL;
}

#ifdef GL_SUPPORTS_RENDERBUFFER
void GL_RenderbufferStorage(GLenum type, Uint32 width, Uint32 height, bool multisample) {
#ifdef GL_SUPPORTS_MULTISAMPLING
	if (multisample) {
		glRenderbufferStorageMultisample(
			GL_RENDERBUFFER, Graphics::MultisamplingEnabled, type, width, height);
	}
	else
#endif
	{
		glRenderbufferStorage(GL_RENDERBUFFER, type, width, height);
	}
}
#endif

// Texture management functions
bool GL_CreateTexture(Texture* texture) {
	GL_TextureData* textureData = (GL_TextureData*)Memory::TrackedCalloc(
		"Texture::DriverData", 1, sizeof(GL_TextureData));

	textureData->TextureTarget = GL_TEXTURE_2D;
	textureData->Accessed = false;
	textureData->Framebuffer = false;
	textureData->Multisampled = false;

	// Set format
	if (TEXTUREFORMAT_IS_YUV(texture->Format)) {
		texture->DriverFormat = texture->Format;
	}
	else {
		texture->DriverFormat = Graphics::TextureFormat;
	}

	textureData->PixelDataType = GL_UNSIGNED_BYTE;

	if (texture->DriverFormat == TextureFormat_YV12 ||
		texture->DriverFormat == TextureFormat_IYUV ||
		texture->DriverFormat == TextureFormat_NV12 ||
		texture->DriverFormat == TextureFormat_NV21) {
		textureData->TextureStorageFormat = GL_MONOCHROME_PIXELFORMAT;
		textureData->PixelDataFormat = GL_MONOCHROME_PIXELFORMAT;
	}
	else if (TEXTUREFORMAT_IS_RGB(texture->DriverFormat)) {
		textureData->TextureStorageFormat = GL_RGB;
		textureData->PixelDataFormat = GL_RGB;
	}
	else {
		textureData->TextureStorageFormat = GL_RGBA;
		textureData->PixelDataFormat = GL_RGBA;
	}

	// Set texture access
	switch (texture->Access) {
	case TextureAccess_RENDERTARGET: {
		textureData->Framebuffer = true;
		glGenFramebuffers(1, &textureData->FBO);

		textureData->RBO = 0;
		textureData->StencilRBO = 0;

#ifdef GL_SUPPORTS_MULTISAMPLING
		textureData->NonMultisampledFBO = 0;
		textureData->NonMultisampledTextureID = 0;

		if (Graphics::MultisamplingEnabled) {
			textureData->TextureTarget = GL_TEXTURE_2D_MULTISAMPLE;
			textureData->Multisampled = true;
		}
#endif

#ifdef GL_SUPPORTS_RENDERBUFFER
		glGenRenderbuffers(1, &textureData->RBO);
		glBindRenderbuffer(GL_RENDERBUFFER, textureData->RBO);
#ifdef USE_PACKED_DEPTH_STENCIL_RENDERBUFFER
		GL_RenderbufferStorage(GL_DEPTH24_STENCIL8,
			texture->Width,
			texture->Height,
			textureData->Multisampled);
		CHECK_GL();
#else
		GL_RenderbufferStorage(
			GL_DEPTH_COMPONENT24, texture->Width, texture->Height, textureData->Multisampled);
		CHECK_GL();

		glGenRenderbuffers(1, &textureData->StencilRBO);
		glBindRenderbuffer(GL_RENDERBUFFER, textureData->StencilRBO);
		GL_RenderbufferStorage(GL_STENCIL_INDEX8,
			texture->Width,
			texture->Height,
			textureData->Multisampled);
		CHECK_GL();
#endif
#endif
		break;
	}
	case TextureAccess_STREAMING: {
		size_t size = texture->Pitch * texture->Height;
#ifdef GL_HAVE_YUV
		if (texture->Format == TextureFormat_YV12 ||
			texture->Format == TextureFormat_IYUV ||
			texture->Format == TextureFormat_NV12 ||
			texture->Format == TextureFormat_NV21) {
			// Need to add size for the U and V planes.
			size += 2 * ((texture->Height + 1) / 2) * ((texture->Pitch + 1) / 2);
		}
#endif
		texture->Pixels = Memory::Realloc(texture->Pixels, size);
		break;
	}
	}

	// Keep a buffer allocated for converting between formats.
	if (texture->KeepDriverPixelsResident()) {
		size_t bpp = Texture::GetFormatBytesPerPixel(texture->DriverFormat);
		size_t size = texture->Width * texture->Height * bpp;

		texture->DriverPixelData = Memory::TrackedCalloc("GL_CreateTexture.texture.DriverPixelData", size, sizeof(Uint8));
	}

	// Get appropriate texture filter
	GLenum textureFilter = GL_NEAREST;
	if (Graphics::TextureInterpolate) {
		textureFilter = GL_LINEAR;
	}

	// Generate texture buffer
	glGenTextures(1, &textureData->TextureID);
	glBindTexture(textureData->TextureTarget, textureData->TextureID);

	// Set target
	switch (textureData->TextureTarget) {
	case GL_TEXTURE_2D:
		glTexImage2D(textureData->TextureTarget,
			0,
			textureData->TextureStorageFormat,
			texture->Width,
			texture->Height,
			0,
			textureData->PixelDataFormat,
			textureData->PixelDataType,
			0);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_MAG_FILTER, textureFilter);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_MIN_FILTER, textureFilter);
		CHECK_GL();
		break;
		{
#ifdef GL_SUPPORTS_MULTISAMPLING
		case GL_TEXTURE_2D_MULTISAMPLE:
			glTexImage2DMultisample(textureData->TextureTarget,
				Graphics::MultisamplingEnabled,
				textureData->PixelDataFormat,
				texture->Width,
				texture->Height,
				GL_TRUE);
			CHECK_GL();

			// Generate the non-multisampled texture
			glGenTextures(1, &textureData->NonMultisampledTextureID);
			glBindTexture(GL_TEXTURE_2D, textureData->NonMultisampledTextureID);
			glTexImage2D(GL_TEXTURE_2D,
				0,
				textureData->TextureStorageFormat,
				texture->Width,
				texture->Height,
				0,
				textureData->PixelDataFormat,
				textureData->PixelDataType,
				0);
			CHECK_GL();
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, textureFilter);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, textureFilter);
			break;
#endif
		}
	default:
		Log::Print(Log::LOG_ERROR, "Unsupported GL texture target!");
		break;
	}

	if (texture->Format == TextureFormat_YV12 || texture->Format == TextureFormat_IYUV) {
#ifdef GL_HAVE_YUV
		textureData->YUV = true;

		glGenTextures(1, &textureData->TextureU);
		glGenTextures(1, &textureData->TextureV);

		glBindTexture(textureData->TextureTarget, textureData->TextureU);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_MAG_FILTER, textureFilter);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_MIN_FILTER, textureFilter);
		glTexImage2D(textureData->TextureTarget,
			0,
			textureData->TextureStorageFormat,
			(texture->Width + 1) / 2,
			(texture->Height + 1) / 2,
			0,
			textureData->PixelDataFormat,
			textureData->PixelDataType,
			NULL);
		CHECK_GL();

		glBindTexture(textureData->TextureTarget, textureData->TextureV);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_MAG_FILTER, textureFilter);
		glTexParameteri(textureData->TextureTarget, GL_TEXTURE_MIN_FILTER, textureFilter);
		glTexImage2D(textureData->TextureTarget,
			0,
			textureData->TextureStorageFormat,
			(texture->Width + 1) / 2,
			(texture->Height + 1) / 2,
			0,
			textureData->PixelDataFormat,
			textureData->PixelDataType,
			NULL);
		CHECK_GL();
#else
		Log::Print(Log::LOG_ERROR, "YUV textures are not supported in this build!");
#endif
	}

	// Setup framebuffer texture
	if (textureData->Framebuffer) {
		glBindFramebuffer(GL_FRAMEBUFFER, textureData->FBO);
		glFramebufferTexture2D(GL_FRAMEBUFFER,
			GL_COLOR_ATTACHMENT0,
			textureData->TextureTarget,
			textureData->TextureID,
			0);

#ifdef GL_SUPPORTS_RENDERBUFFER
		glBindRenderbuffer(GL_RENDERBUFFER, textureData->RBO);
#ifdef USE_PACKED_DEPTH_STENCIL_RENDERBUFFER
		glFramebufferRenderbuffer(
			GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, textureData->RBO);
		CHECK_GL();

		glFramebufferRenderbuffer(
			GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, textureData->RBO);
#else
		glFramebufferRenderbuffer(
			GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, textureData->RBO);
		CHECK_GL();

		glFramebufferRenderbuffer(GL_FRAMEBUFFER,
			GL_STENCIL_ATTACHMENT,
			GL_RENDERBUFFER,
			textureData->StencilRBO);
#endif
		CHECK_GL();
#endif

		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
			Log::Print(Log::LOG_ERROR, "glFramebufferRenderbuffer() failed!");
			CHECK_GL();

			textureData->Framebuffer = false;
			textureData->Multisampled = false;

			glDeleteFramebuffers(1, &textureData->FBO);
#ifdef GL_SUPPORTS_RENDERBUFFER
			if (textureData->RBO) {
				glDeleteRenderbuffers(1, &textureData->RBO);
			}
			if (textureData->StencilRBO) {
				glDeleteRenderbuffers(1, &textureData->StencilRBO);
			}
#endif
		}

#ifdef GL_SUPPORTS_MULTISAMPLING
		if (textureData->Multisampled) {
			glGenFramebuffers(1, &textureData->NonMultisampledFBO);
			glBindFramebuffer(GL_FRAMEBUFFER, textureData->NonMultisampledFBO);
			glFramebufferTexture2D(GL_FRAMEBUFFER,
				GL_COLOR_ATTACHMENT0,
				GL_TEXTURE_2D,
				textureData->NonMultisampledTextureID,
				0);

			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
				Log::Print(Log::LOG_ERROR, "glFramebufferRenderbuffer() failed!");
				CHECK_GL();

				textureData->Framebuffer = false;
				textureData->Multisampled = false;

				glDeleteFramebuffers(1, &textureData->FBO);
				glDeleteFramebuffers(1, &textureData->NonMultisampledFBO);

#ifdef GL_SUPPORTS_RENDERBUFFER
				if (textureData->RBO) {
					glDeleteRenderbuffers(1, &textureData->RBO);
				}
				if (textureData->StencilRBO) {
					glDeleteRenderbuffers(1, &textureData->StencilRBO);
				}
#endif
			}
		}
#endif

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
#ifdef GL_SUPPORTS_RENDERBUFFER
		glBindRenderbuffer(GL_RENDERBUFFER, 0);
#endif
	}

	glBindTexture(textureData->TextureTarget, 0);

	texture->ID = textureData->TextureID;
	texture->DriverData = textureData;

	return true;
}
Texture* GLRenderer::CreateTexture(int format, int access, Uint32 width, Uint32 height) {
	Texture* texture = Texture::New(format, access, width, height);

	GL_CreateTexture(texture);

	Graphics::TextureMap->Put(texture->ID, texture);

	return texture;
}
bool GLRenderer::ReinitializeTexture(Texture* texture,
	int format,
	int access,
	Uint32 width,
	Uint32 height) {
	if (texture->DriverData != nullptr) {
		GLRenderer::DisposeTexture(texture);
	}

	if (!Texture::Reinitialize(texture, format, access, width, height)) {
		return false;
	}

	return GL_CreateTexture(texture);
}
int GLRenderer::LockTexture(Texture* texture, void** pixels, int* pitch) {
	return 0;
}
int GLRenderer::UpdateTexture(Texture* texture, SDL_Rect* src, void* pixels, int pitch) {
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

	GL_TextureData* textureData = (GL_TextureData*)texture->DriverData;
	glBindTexture(textureData->TextureTarget, textureData->TextureID);
	glTexSubImage2D(textureData->TextureTarget,
		0,
		inputPixelsX,
		inputPixelsY,
		inputPixelsW,
		inputPixelsH,
		textureData->PixelDataFormat,
		textureData->PixelDataType,
		pixels);
	CHECK_GL();

	return 0;
}
int GLRenderer::UpdateTextureYUV(Texture* texture,
	SDL_Rect* src,
	void* pixelsY,
	int pitchY,
	void* pixelsU,
	int pitchU,
	void* pixelsV,
	int pitchV) {
#ifdef GL_HAVE_YUV
	int inputPixelsX = 0;
	int inputPixelsY = 0;
	int inputPixelsW = texture->Width;
	int inputPixelsH = texture->Height;
	if (src) {
		inputPixelsX = src->x;
		inputPixelsY = src->y;
		inputPixelsW = src->w;
		inputPixelsH = src->h;
	}

	GL_TextureData* textureData = (GL_TextureData*)texture->DriverData;

	glBindTexture(textureData->TextureTarget, textureData->TextureID);
	glTexSubImage2D(textureData->TextureTarget,
		0,
		inputPixelsX,
		inputPixelsY,
		inputPixelsW,
		inputPixelsH,
		textureData->PixelDataFormat,
		textureData->PixelDataType,
		pixelsY);
	CHECK_GL();

	inputPixelsX = inputPixelsX / 2;
	inputPixelsY = inputPixelsY / 2;
	inputPixelsW = (inputPixelsW + 1) / 2;
	inputPixelsH = (inputPixelsH + 1) / 2;

	glBindTexture(textureData->TextureTarget,
		texture->Format != TextureFormat_YV12 ? textureData->TextureV
						      : textureData->TextureU);

	glTexSubImage2D(textureData->TextureTarget,
		0,
		inputPixelsX,
		inputPixelsY,
		inputPixelsW,
		inputPixelsH,
		textureData->PixelDataFormat,
		textureData->PixelDataType,
		pixelsU);
	CHECK_GL();

	glBindTexture(textureData->TextureTarget,
		texture->Format != TextureFormat_YV12 ? textureData->TextureU
						      : textureData->TextureV);

	glTexSubImage2D(textureData->TextureTarget,
		0,
		inputPixelsX,
		inputPixelsY,
		inputPixelsW,
		inputPixelsH,
		textureData->PixelDataFormat,
		textureData->PixelDataType,
		pixelsV);
	CHECK_GL();
#endif
	return 0;
}
void GLRenderer::CopyTexturePixels(Texture* dest,
	int destX,
	int destY,
	Texture* src,
	int srcX,
	int srcY,
	int srcWidth,
	int srcHeight) {
	GL_TextureData* destTextureData = (GL_TextureData*)dest->DriverData;
	GL_TextureData* srcTextureData = (GL_TextureData*)src->DriverData;

	if (destTextureData == nullptr || srcTextureData == nullptr) {
		return;
	}

	int destWidth, destHeight;

	if (!Texture::ClipCopyRegion(src->Width,
		    src->Height,
		    srcX,
		    srcY,
		    srcWidth,
		    srcHeight,
		    dest->Width,
		    dest->Height,
		    destX,
		    destY,
		    destWidth,
		    destHeight)) {
		return;
	}

	if (srcTextureData->Framebuffer) {
#ifdef GL_SUPPORTS_MULTISAMPLING
		if (srcTextureData->Multisampled) {
			GL_BlitMultisampledTexture(src);
			glBindFramebuffer(GL_READ_FRAMEBUFFER, srcTextureData->NonMultisampledFBO);
		}
		else
#endif
		{
#ifdef GL_ES
			glBindFramebuffer(GL_FRAMEBUFFER, srcTextureData->FBO);
#else
			glBindFramebuffer(GL_READ_FRAMEBUFFER, srcTextureData->FBO);
#endif
		}

		// TODO: Reading the entire texture isn't as efficient.
		ReadFramebuffer(src->Pixels, 0, 0, src->Width, src->Height);

#ifdef GL_ES
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
#else
		glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
#endif

		// Convert from RGBA to the texture's actual format
		if (src->Format != Graphics::TextureFormat) {
			Texture::Convert(src->Pixels,
				Graphics::TextureFormat,
				src->Pitch,
				srcX,
				srcY,
				src->Pixels,
				src->Format,
				src->Pitch,
				srcX,
				srcY,
				srcWidth,
				srcHeight);
		}
	}

	Texture::Convert((Uint8*)src->Pixels,
		src->Format,
		src->Pitch,
		srcX,
		srcY,
		(Uint8*)dest->Pixels,
		dest->Format,
		dest->Pitch,
		destX,
		destY,
		destWidth,
		destHeight);
}
GLenum GL_GetTextureMinFilterMode(int filterMode) {
	switch (filterMode) {
	case TextureFilter_NEAREST:
		return GL_NEAREST;
	case TextureFilter_LINEAR:
		return GL_LINEAR;
	case TextureFilter_NEAREST_MIPMAP_NEAREST:
		return GL_NEAREST_MIPMAP_NEAREST;
	case TextureFilter_LINEAR_MIPMAP_NEAREST:
		return GL_LINEAR_MIPMAP_NEAREST;
	case TextureFilter_NEAREST_MIPMAP_LINEAR:
		return GL_NEAREST_MIPMAP_LINEAR;
	case TextureFilter_LINEAR_MIPMAP_LINEAR:
		return GL_LINEAR_MIPMAP_LINEAR;
	default:
		return GL_NEAREST;
	}
}
GLenum GL_GetTextureMagFilterMode(int filterMode) {
	switch (filterMode) {
	case TextureFilter_NEAREST:
		return GL_NEAREST;
	case TextureFilter_LINEAR:
		return GL_LINEAR;
	default:
		return GL_NEAREST;
	}
}
void GLRenderer::SetTextureMinFilter(Texture* texture, int filterMode) {
	GL_TextureData* textureData = (GL_TextureData*)texture->DriverData;

	GLenum textureFilter = GL_GetTextureMinFilterMode(filterMode);

	glBindTexture(textureData->TextureTarget, GLRenderer::GetTextureID(textureData));
	glTexParameteri(textureData->TextureTarget, GL_TEXTURE_MIN_FILTER, textureFilter);
}
void GLRenderer::SetTextureMagFilter(Texture* texture, int filterMode) {
	GL_TextureData* textureData = (GL_TextureData*)texture->DriverData;

	GLenum textureFilter = GL_GetTextureMagFilterMode(filterMode);

	glBindTexture(textureData->TextureTarget, GLRenderer::GetTextureID(textureData));
	glTexParameteri(textureData->TextureTarget, GL_TEXTURE_MAG_FILTER, textureFilter);
}
void GLRenderer::UnlockTexture(Texture* texture) {}
void GLRenderer::DisposeTexture(Texture* texture) {
	GL_TextureData* textureData = (GL_TextureData*)texture->DriverData;
	if (!textureData) {
		return;
	}

	if (textureData->Framebuffer) {
		glDeleteFramebuffers(1, &textureData->FBO);
#ifdef GL_SUPPORTS_RENDERBUFFER
		if (textureData->RBO) {
			glDeleteRenderbuffers(1, &textureData->RBO);
		}
		if (textureData->StencilRBO) {
			glDeleteRenderbuffers(1, &textureData->StencilRBO);
		}
#endif
#ifdef GL_SUPPORTS_MULTISAMPLING
		if (textureData->Multisampled) {
			glDeleteFramebuffers(1, &textureData->NonMultisampledFBO);
		}
#endif
	}
#ifdef GL_HAVE_YUV
	if (textureData->YUV) {
		glDeleteTextures(1, &textureData->TextureU);
		glDeleteTextures(1, &textureData->TextureV);
	}
#endif
	if (textureData->TextureID) {
		glDeleteTextures(1, &textureData->TextureID);
	}
#ifdef GL_SUPPORTS_MULTISAMPLING
	if (textureData->NonMultisampledTextureID) {
		glDeleteTextures(1, &textureData->NonMultisampledTextureID);
	}
#endif

	Memory::Free(textureData);

	texture->DriverData = nullptr;
}

// Viewport and view-related functions
bool GLRenderer::SetRenderTarget(Texture* texture) {
	GL_ScreenTextureDirty = true;

	if (texture == NULL) {
		glBindFramebuffer(GL_FRAMEBUFFER, DefaultFramebuffer);

#ifdef GL_SUPPORTS_RENDERBUFFER
		glBindRenderbuffer(GL_RENDERBUFFER, DefaultRenderbuffer);
#endif
	}
	else {
		GL_TextureData* textureData = (GL_TextureData*)texture->DriverData;
		if (!textureData->Framebuffer) {
			Log::Print(Log::LOG_WARN, "Cannot render to non-framebuffer texture!");
			return false;
		}

		glBindFramebuffer(GL_FRAMEBUFFER, textureData->FBO);

#ifdef GL_SUPPORTS_RENDERBUFFER
		glBindRenderbuffer(GL_RENDERBUFFER, textureData->RBO);
#endif
	}

	return true;
}
void GLRenderer::ReadFramebuffer(void* pixels, int x, int y, int width, int height) {
	glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);

	if (Graphics::CurrentRenderTarget) {
		return;
	}

	Uint32* data = (Uint32*)pixels;
	Uint32* row = (Uint32*)Memory::TrackedMalloc("GLRenderer::ReadFramebuffer.row", width * sizeof(Uint32));
	if (!row) {
		return;
	}

	for (int i = 0; i < height / 2; i++) {
		memcpy(row, &data[i * width], width * 4);
		memcpy(&data[i * width], &data[(height - 1 - i) * width], width * 4);
		memcpy(&data[(height - 1 - i) * width], row, width * 4);
	}

	Memory::Free(row);
}
void GL_PrepareScreenTexture(bool onlyIfDirty) {
	int width, height;
	Graphics::GetScreenSize(width, height);
	width *= RetinaScale;
	height *= RetinaScale;

	if (GL_ScreenTexture == nullptr || (unsigned)width > GL_ScreenTextureWidth || (unsigned)height > GL_ScreenTextureHeight) {
		if (GL_ScreenTexture != nullptr) {
			GLRenderer::DisposeTexture(GL_ScreenTexture);
		}

		GL_ScreenTextureWidth = std::max(GL_ScreenTextureWidth, (unsigned)width);
		GL_ScreenTextureHeight = std::max(GL_ScreenTextureHeight, (unsigned)height);
		GL_ScreenTexture = Graphics::CreateTexture(TextureFormat_RGBA8888, TextureAccess_STATIC, GL_ScreenTextureWidth, GL_ScreenTextureHeight);
		GL_ScreenTextureDirty = true;
	}

	GL_TextureData* textureData = (GL_TextureData*)GL_ScreenTexture->DriverData;
	glBindTexture(GL_TEXTURE_2D, textureData->TextureID);

	if (onlyIfDirty && !GL_ScreenTextureDirty) {
		return;
	}

	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);
	CHECK_GL();

	GL_ScreenTextureDirty = false;
}
void GLRenderer::UpdateWindowSize(int width, int height) {
	GLRenderer::UpdateViewport();
}
void GLRenderer::UpdateViewport() {
	Viewport* vp = &Graphics::CurrentViewport;
	if (Graphics::CurrentRenderTarget) {
		glViewport(vp->X, vp->Y, vp->Width, vp->Height);

		RetinaScale = 1.0;
	}
	else {
		int w, h, ww, wh;
		SDL_GL_GetDrawableSize(Application::Window, &w, &h);
		SDL_GetWindowSize(Application::Window, &ww, &wh);

		RetinaScale = 1.0;
		if (h > wh) {
			RetinaScale = h / wh;
		}

		glViewport(vp->X * RetinaScale,
			(wh - vp->Y - vp->Height) * RetinaScale,
			vp->Width * RetinaScale,
			vp->Height * RetinaScale);
	}

	GLRenderer::UpdateOrtho(0.0f, 0.0f, vp->Width, vp->Height);
	GLRenderer::UpdateProjectionMatrix();
}
void GLRenderer::UpdateClipRect() {
	ClipArea clip = Graphics::CurrentClip;
	if (Graphics::CurrentClip.Enabled) {
		Viewport view = Graphics::CurrentViewport;

		if (!GL_ClippingEnabled) {
			glEnable(GL_SCISSOR_TEST);
		}

		if (Graphics::CurrentRenderTarget) {
			glScissor((view.X + clip.X) * RetinaScale,
				(view.Y + clip.Y) * RetinaScale,
				(clip.Width) * RetinaScale,
				(clip.Height) * RetinaScale);
		}
		else {
			int w, h;
			float scaleW = RetinaScale, scaleH = RetinaScale;
			SDL_GetWindowSize(Application::Window, &w, &h);

			View* currentView = Graphics::CurrentView;
			scaleW *= w / currentView->Width;
			scaleH *= h / currentView->Height;

			glScissor((view.X + clip.X) * scaleW,
				h * RetinaScale - (view.Y + clip.Y + clip.Height) * scaleH,
				(clip.Width) * scaleW,
				(clip.Height) * scaleH);
		}

		GL_ClippingEnabled = true;
	}
	else if (GL_ClippingEnabled) {
		glDisable(GL_SCISSOR_TEST);
		GL_ClippingEnabled = false;
	}
}
void GLRenderer::UpdateOrtho(float left, float top, float right, float bottom) {
	// The window can be resized or made fullscreen before the views are created
	if (!Scene::Views[Scene::ViewCurrent].ProjectionMatrix) {
		return;
	}
	Matrix4x4::Ortho(Scene::Views[Scene::ViewCurrent].ProjectionMatrix,
		left,
		right,
		top,
		bottom,
		-500.0f,
		500.0f);
}
void GLRenderer::UpdatePerspective(float fovy, float aspect, float nearv, float farv) {
	Matrix4x4* matrix = Scene::Views[Scene::ViewCurrent].ProjectionMatrix;

	MakePerspectiveMatrix(matrix, fovy, nearv, farv, aspect);

	matrix->Values[5] *= -1.0f;
}
void GLRenderer::UpdateProjectionMatrix() {}
void GLRenderer::MakePerspectiveMatrix(Matrix4x4* out,
	float fov,
	float near,
	float far,
	float aspect) {
	float f = 1.0f / tanf(fov / 2.0f);
	float delta = far - near;

	f *= 2.0f;

	out->Values[0] = f / aspect;
	out->Values[1] = 0.0f;
	out->Values[2] = 0.0f;
	out->Values[3] = 0.0f;

	out->Values[4] = 0.0f;
	out->Values[5] = -f;
	out->Values[6] = 0.0f;
	out->Values[7] = 0.0f;

	out->Values[8] = 0.0f;
	out->Values[9] = 0.0f;
	out->Values[10] = -near / delta;
	out->Values[11] = -1.0f;

	out->Values[12] = 0.0f;
	out->Values[13] = 0.0f;
	out->Values[14] = -(near * far) / delta;
	out->Values[15] = 0.0f;
}

// Shader-related functions
Shader* GLRenderer::CreateShader() {
	return new GLShader();
}
void GLRenderer::SetUserShader(Shader* shaderPtr) {
	GLShader* shader = (GLShader*)shaderPtr;
	if (shader == nullptr) {
		GL_PrepareShader(nullptr);
		return;
	}

	GL_SetShader(shader);
}
int GLRenderer::GetTextureID(void* ptr) {
	GL_TextureData* textureData = (GL_TextureData*)ptr;

#ifdef GL_SUPPORTS_MULTISAMPLING
	if (textureData->Multisampled) {
		return textureData->NonMultisampledTextureID;
	}
#endif

	return textureData->TextureID;
}
void GLRenderer::BindTexture(Texture* texture, int textureUnit) {
	int textureID = 0;
	if (texture != nullptr) {
		GL_TextureData* textureData = (GL_TextureData*)texture->DriverData;
		textureID = GLRenderer::GetTextureID(textureData);
	}

	BindTexture(textureID, textureUnit);
}
void GLRenderer::BindTexture(int textureID, int textureUnit) {
	SetTextureUnit(textureUnit);
	glBindTexture(GL_TEXTURE_2D, textureID);
}
int GLRenderer::GetTextureUnit() {
	return GL_CurrentTextureUnit;
}
void GLRenderer::SetTextureUnit(int textureUnit) {
	int maxTextureUnits = (int)Graphics::MaxTextureUnits;
	if (textureUnit < 0) {
		textureUnit = 0;
	}
	else if (textureUnit >= maxTextureUnits) {
		textureUnit = maxTextureUnits - 1;
	}

	if (GL_CurrentTextureUnit != textureUnit) {
		GL_ActiveTexture = GL_TEXTURE0 + textureUnit;
		GL_CurrentTextureUnit = textureUnit;

		glActiveTexture(GL_ActiveTexture);
	}
}

int GLRenderer::GetCurrentProgram() {
	if (CurrentShader) {
		return CurrentShader->ProgramID;
	}

	return 0;
}
void GLRenderer::SetCurrentProgram(int program) {
	glUseProgram(program);
	CHECK_GL();
}

// Filter-related functions
void GLRenderer::SetFilter(int filter) {
	CurrentFilter = filter;
}

// Palette-related functions
void GLRenderer::UpdateGlobalPalette(Texture* texture) {
	if (texture != nullptr) {
		GL_PaletteTexture = (GL_TextureData*)texture->DriverData;
	}
	else {
		GL_PaletteTexture = nullptr;
	}
}
void GLRenderer::UpdatePaletteIndexTable(Texture* texture) {
	if (texture != nullptr) {
		GL_PaletteIndexTexture = (GL_TextureData*)texture->DriverData;
	}
	else {
		GL_PaletteIndexTexture = nullptr;
	}
}

// These guys
void GLRenderer::Clear() {
	GL_ScreenTextureDirty = true;

	GLenum bits = GL_COLOR_BUFFER_BIT;

	if (Graphics::StencilEnabled) {
		bits |= GL_STENCIL_BUFFER_BIT;
	}

	if (UseDepthTesting) {
#ifdef GL_ES
		glClearDepthf(1.0f);
#else
		glClearDepth(1.0f);
#endif

		bits |= GL_DEPTH_BUFFER_BIT;
	}

	glClear(bits);
}
void GLRenderer::Present() {
	SDL_GL_SwapWindow(Application::Window);
	CHECK_GL();
}

// Draw mode setting functions
void GLRenderer::SetBlendColor(float r, float g, float b, float a) {}
void GLRenderer::SetBlendMode(int srcC, int dstC, int srcA, int dstA) {
	glBlendFuncSeparate(GL_GetBlendFactorFromHatchEnum(srcC),
		GL_GetBlendFactorFromHatchEnum(dstC),
		GL_GetBlendFactorFromHatchEnum(srcA),
		GL_GetBlendFactorFromHatchEnum(dstA));
}

void GLRenderer::SetBlendEquation(int equ)
{
	glBlendEquationSeparate(GL_GetBlendEquFromHatchEnum(equ), GL_FUNC_ADD);
}

void GLRenderer::SetTintColor(float r, float g, float b, float a) {}
void GLRenderer::SetTintMode(int mode) {}
void GLRenderer::SetTintEnabled(bool enabled) {}
void GLRenderer::SetLineWidth(float n) {
	glLineWidth(n);
}

// Stencil functions
void GLRenderer::SetStencilEnabled(bool enabled) {
	if (enabled) {
		glEnable(GL_STENCIL_TEST);
	}
	else {
		glDisable(GL_STENCIL_TEST);
	}
}
void GLRenderer::SetStencilTestFunc(int stencilTest) {
	GLenum funcTest = GL_ALWAYS;

	switch (stencilTest) {
	case StencilTest_Never:
		funcTest = GL_NEVER;
		break;
	case StencilTest_Always:
		funcTest = GL_ALWAYS;
		break;
	case StencilTest_Equal:
		funcTest = GL_EQUAL;
		break;
	case StencilTest_NotEqual:
		funcTest = GL_NOTEQUAL;
		break;
	case StencilTest_Less:
		funcTest = GL_LESS;
		break;
	case StencilTest_Greater:
		funcTest = GL_GREATER;
		break;
	case StencilTest_LEqual:
		funcTest = GL_LEQUAL;
		break;
	case StencilTest_GEqual:
		funcTest = GL_GEQUAL;
		break;
	default:
		return;
	}

	if (funcTest != GL_StencilFuncTest) {
		GL_StencilFuncTest = funcTest;

		glStencilFunc(GL_StencilFuncTest, GL_StencilValue, 0xFF);
	}
}
GLenum GL_StencilOpToEnum(int stencilOp) {
	switch (stencilOp) {
	case StencilOp_Keep:
		return GL_KEEP;
	case StencilOp_Zero:
		return GL_ZERO;
	case StencilOp_Incr:
		return GL_INCR;
	case StencilOp_Decr:
		return GL_DECR;
	case StencilOp_Invert:
		return GL_INVERT;
	case StencilOp_Replace:
		return GL_REPLACE;
	case StencilOp_IncrWrap:
		return GL_INCR_WRAP;
	case StencilOp_DecrWrap:
		return GL_DECR_WRAP;
	}

	return GL_KEEP;
}
void GLRenderer::SetStencilPassFunc(int stencilOp) {
	GLenum opPass = GL_StencilOpToEnum(stencilOp);

	if (opPass != GL_StencilOpPass) {
		GL_StencilOpPass = opPass;

		glStencilOp(GL_StencilOpFail, GL_KEEP, GL_StencilOpPass);
	}
}
void GLRenderer::SetStencilFailFunc(int stencilOp) {
	GLenum opFail = GL_StencilOpToEnum(stencilOp);

	if (opFail != GL_StencilOpFail) {
		GL_StencilOpFail = opFail;

		glStencilOp(GL_StencilOpFail, GL_KEEP, GL_StencilOpPass);
	}
}
void GLRenderer::SetStencilValue(int value) {
	if (value != GL_StencilValue) {
		GL_StencilValue = value;

		glStencilFunc(GL_StencilFuncTest, GL_StencilValue, 0xFF);
	}
}
void GLRenderer::SetStencilMask(int mask) {
	if (mask != GL_StencilMask) {
		GL_StencilMask = mask;

		glStencilMask(GL_StencilMask);
	}
}
void GLRenderer::ClearStencil() {
	glClear(GL_STENCIL_BUFFER_BIT);
}

// Primitive drawing functions
void GLRenderer::StrokeLine(float x1, float y1, float x2, float y2) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothStroke) {
		glEnable(GL_LINE_SMOOTH);
	}
#endif

	GL_Predraw(NULL);

	float v[6];
	v[0] = x1;
	v[1] = y1;
	v[2] = 0.0f;
	v[3] = x2;
	v[4] = y2;
	v[5] = 0.0f;

	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(GLRenderer::CurrentShader->LocPosition, 3, GL_FLOAT, GL_FALSE, 0, v);
	glDrawArrays(GL_LINES, 0, 2);
	CHECK_GL();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothStroke) {
		glDisable(GL_LINE_SMOOTH);
	}
#endif
}
void GLRenderer::StrokeCircle(float x, float y, float rad, float thickness) {
	if (thickness > 1.0f) {
		float outer = rad + thickness * 0.5f;
		float inner = outer - thickness;
		if (inner <= 0.0f) {
			GLRenderer::FillCircle(x, y, rad);
			return;
		}

		for (int i = 0; i < 361; i++) {
			GL_ThickCircleVertices[i * 2] = GL_Vec2{x + GL_CircleUnit[i].x * outer, y + GL_CircleUnit[i].y * outer};
			GL_ThickCircleVertices[i * 2 + 1] = GL_Vec2{x + GL_CircleUnit[i].x * inner, y + GL_CircleUnit[i].y * inner};
		}

		GL_Predraw(NULL);

		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glVertexAttribPointer(CurrentShader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, GL_ThickCircleVertices);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 361 * 2);
		CHECK_GL();
		return;
	}

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothStroke) {
		glEnable(GL_LINE_SMOOTH);
	}
#endif

	Graphics::Save();
	Graphics::Translate(x, y, 0.0f);
	Graphics::Scale(rad, rad, 1.0f);
	GL_Predraw(NULL);

	glBindBuffer(GL_ARRAY_BUFFER, BufferCircleStroke);
	glVertexAttribPointer(CurrentShader->LocPosition, 3, GL_FLOAT, GL_FALSE, 0, 0);
	glDrawArrays(GL_LINE_STRIP, 0, 361);
	CHECK_GL();
	Graphics::Restore();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothStroke) {
		glDisable(GL_LINE_SMOOTH);
	}
#endif
}
void GLRenderer::StrokeEllipse(float x, float y, float w, float h) {
	Graphics::Save();
	Graphics::Translate(x + w / 2, y + h / 2, 0.0f);
	Graphics::Scale(w / 2, h / 2, 1.0f);
	GL_Predraw(NULL);

	glBindBuffer(GL_ARRAY_BUFFER, BufferCircleStroke);
	glVertexAttribPointer(CurrentShader->LocPosition, 3, GL_FLOAT, GL_FALSE, 0, 0);
	glDrawArrays(GL_LINE_STRIP, 0, 361);
	CHECK_GL();
	Graphics::Restore();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothStroke) {
		glDisable(GL_LINE_SMOOTH);
	}
#endif
}
void GLRenderer::StrokeRectangle(float x, float y, float w, float h) {
	w--;
	h--;

	if (w <= 0.0 || h <= 0.0) {
		return;
	}

	GL_Predraw(NULL);

#define MAKE_QUAD_SHAPE_WITH_TRIS(v, x1, y1, x2, y2) { \
	(v)[0] = GL_Vec2{x1, y1}; \
	(v)[1] = GL_Vec2{x2, y1}; \
	(v)[2] = GL_Vec2{x1, y2}; \
	(v)[3] = GL_Vec2{x2, y1}; \
	(v)[4] = GL_Vec2{x1, y2}; \
	(v)[5] = GL_Vec2{x2, y2}; \
}

	GL_Vec2 v[24];

	MAKE_QUAD_SHAPE_WITH_TRIS(v, x, y, x + w, y + 1);
	MAKE_QUAD_SHAPE_WITH_TRIS(v + 6, x + w, y, x + w + 1, y + h + 1); // +1 in the last arg is intentional
	MAKE_QUAD_SHAPE_WITH_TRIS(v + 12, x, y + h, x + w, y + h + 1);
	MAKE_QUAD_SHAPE_WITH_TRIS(v + 18, x, y + 1, x + 1, y + h); // +1 in the third arg is intentional

#undef MAKE_QUAD_SHAPE_WITH_TRIS

	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(GLRenderer::CurrentShader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, v);
	glDrawArrays(GL_TRIANGLES, 0, 24);
	CHECK_GL();
}
void GLRenderer::FillCircle(float x, float y, float rad) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	Graphics::Save();
	Graphics::Translate(x, y, 0.0f);
	Graphics::Scale(rad, rad, 1.0f);
	GL_Predraw(NULL);

	glBindBuffer(GL_ARRAY_BUFFER, BufferCircleFill);
	glVertexAttribPointer(CurrentShader->LocPosition, 3, GL_FLOAT, GL_FALSE, 0, 0);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 362);
	CHECK_GL();
	Graphics::Restore();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif
}
void GLRenderer::FillEllipse(float x, float y, float w, float h) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	Graphics::Save();
	Graphics::Translate(x + w / 2, y + h / 2, 0.0f);
	Graphics::Scale(w / 2, h / 2, 1.0f);
	GL_Predraw(NULL);

	glBindBuffer(GL_ARRAY_BUFFER, BufferCircleFill);
	glVertexAttribPointer(CurrentShader->LocPosition, 3, GL_FLOAT, GL_FALSE, 0, 0);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 362);
	CHECK_GL();
	Graphics::Restore();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif
}
void GLRenderer::FillRectangle(float x, float y, float w, float h) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	GL_Predraw(NULL);

	GL_Vec2 v[4];
	v[0] = GL_Vec2{x, y};
	v[1] = GL_Vec2{x + w, y};
	v[2] = GL_Vec2{x, y + h};
	v[3] = GL_Vec2{x + w, y + h};
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(GLRenderer::CurrentShader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, v);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	CHECK_GL();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif
}
void GLRenderer::FillTriangle(float x1, float y1, float x2, float y2, float x3, float y3) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	GL_Vec2 v[3];
	v[0] = GL_Vec2{x1, y1};
	v[1] = GL_Vec2{x2, y2};
	v[2] = GL_Vec2{x3, y3};

	GL_Predraw(NULL);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(CurrentShader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, v);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	CHECK_GL();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif
}
void GLRenderer::FillTriangleBlend(float* xc, float* yc, int* colors) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	GL_Predraw(NULL, 0, true);

	GLShader* shader = GLRenderer::CurrentShader;

	GL_Vec2 v[3];
	v[0] = GL_Vec2{xc[0], yc[0]};
	v[1] = GL_Vec2{xc[1], yc[1]};
	v[2] = GL_Vec2{xc[2], yc[2]};

	float c[4 * 3];
	ColorUtils::SeparateRGB(colors[0], &c[0]);
	c[3] = 1.0;
	ColorUtils::SeparateRGB(colors[1], &c[4]);
	c[7] = 1.0;
	ColorUtils::SeparateRGB(colors[2], &c[8]);
	c[11] = 1.0;

	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(shader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, v);
	glVertexAttribPointer(shader->LocVaryingColor, 4, GL_FLOAT, GL_FALSE, 0, c);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 3);
	CHECK_GL();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif
}
void GLRenderer::FillQuad(float* xc, float* yc) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	GL_Predraw(NULL);

	GLShader* shader = GLRenderer::CurrentShader;

	GL_Vec2 v[4];
	v[0] = GL_Vec2{xc[0], yc[0]};
	v[1] = GL_Vec2{xc[1], yc[1]};
	v[2] = GL_Vec2{xc[2], yc[2]};
	v[3] = GL_Vec2{xc[3], yc[3]};

	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(shader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, v);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
	CHECK_GL();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif
}
void GLRenderer::FillQuadBlend(float* xc, float* yc, int* colors) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	GL_Predraw(NULL, 0, true);

	GLShader* shader = GLRenderer::CurrentShader;

	GL_Vec2 v[4];
	v[0] = GL_Vec2{xc[0], yc[0]};
	v[1] = GL_Vec2{xc[1], yc[1]};
	v[2] = GL_Vec2{xc[2], yc[2]};
	v[3] = GL_Vec2{xc[3], yc[3]};

	float c[4 * 4];
	ColorUtils::SeparateRGB(colors[0], &c[0]);
	c[3] = 1.0;
	ColorUtils::SeparateRGB(colors[1], &c[4]);
	c[7] = 1.0;
	ColorUtils::SeparateRGB(colors[2], &c[8]);
	c[11] = 1.0;
	ColorUtils::SeparateRGB(colors[3], &c[12]);
	c[15] = 1.0;

	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(shader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, v);
	glVertexAttribPointer(shader->LocVaryingColor, 4, GL_FLOAT, GL_FALSE, 0, c);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
	CHECK_GL();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif
}
void GLRenderer::DrawTriangle(Texture* texture,
	float* xc,
	float* yc,
	float* tu,
	float* tv,
	int* colors) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	GL_Predraw(texture, Graphics::UsePaletteIndexLines ? PALETTE_INDEX_TABLE_ID : 0, true);

	GLShader* shader = GLRenderer::CurrentShader;

	GL_Vec2 v[3];
	v[0] = GL_Vec2{xc[0], yc[0]};
	v[1] = GL_Vec2{xc[1], yc[1]};
	v[2] = GL_Vec2{xc[2], yc[2]};

	float texCoords[2 * 3];
	texCoords[0] = tu[0];
	texCoords[1] = tv[0];
	texCoords[2] = tu[1];
	texCoords[3] = tv[1];
	texCoords[4] = tu[2];
	texCoords[5] = tv[2];

	float c[4 * 3];
	ColorUtils::SeparateRGB(colors[0], &c[0]);
	c[3] = 1.0;
	ColorUtils::SeparateRGB(colors[1], &c[4]);
	c[7] = 1.0;
	ColorUtils::SeparateRGB(colors[2], &c[8]);
	c[11] = 1.0;

	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(shader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, v);
	glVertexAttribPointer(shader->LocTexCoord, 2, GL_FLOAT, GL_FALSE, 0, texCoords);
	glVertexAttribPointer(shader->LocVaryingColor, 4, GL_FLOAT, GL_FALSE, 0, c);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 3);
	CHECK_GL();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif
}
void GLRenderer::DrawQuad(Texture* texture,
	float* xc,
	float* yc,
	float* tu,
	float* tv,
	int* colors) {
#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	GL_Predraw(texture, Graphics::UsePaletteIndexLines ? PALETTE_INDEX_TABLE_ID : 0, true);

	GLShader* shader = GLRenderer::CurrentShader;

	GL_Vec2 v[4];
	v[0] = GL_Vec2{xc[0], yc[0]};
	v[1] = GL_Vec2{xc[1], yc[1]};
	v[2] = GL_Vec2{xc[2], yc[2]};
	v[3] = GL_Vec2{xc[3], yc[3]};

	float texCoords[2 * 4];
	texCoords[0] = tu[0];
	texCoords[1] = tv[0];
	texCoords[2] = tu[1];
	texCoords[3] = tv[1];
	texCoords[4] = tu[2];
	texCoords[5] = tv[2];
	texCoords[6] = tu[3];
	texCoords[7] = tv[3];

	float c[4 * 4];
	ColorUtils::SeparateRGB(colors[0], &c[0]);
	c[3] = 1.0;
	ColorUtils::SeparateRGB(colors[1], &c[4]);
	c[7] = 1.0;
	ColorUtils::SeparateRGB(colors[2], &c[8]);
	c[11] = 1.0;
	ColorUtils::SeparateRGB(colors[3], &c[12]);
	c[15] = 1.0;

	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(shader->LocPosition, 2, GL_FLOAT, GL_FALSE, 0, v);
	glVertexAttribPointer(shader->LocTexCoord, 2, GL_FLOAT, GL_FALSE, 0, texCoords);
	glVertexAttribPointer(shader->LocVaryingColor, 4, GL_FLOAT, GL_FALSE, 0, c);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
	CHECK_GL();

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif
}
Uint32 GLRenderer::CreateTexturedShapeBuffer(float* data, int vertexCount) {
	// x, y, z, u, v
	Uint32 bufferID;
	glGenBuffers(1, &bufferID);
	glBindBuffer(GL_ARRAY_BUFFER, bufferID);
	glBufferData(GL_ARRAY_BUFFER, sizeof(float) * vertexCount * 5, data, GL_STATIC_DRAW);
	CHECK_GL();
	return bufferID;
}
void GLRenderer::DrawTexturedShapeBuffer(Texture* texture, Uint32 bufferID, int vertexCount) {
	GL_Predraw(texture);

	// glEnableVertexAttribArray(GLRenderer::CurrentShader->LocTexCoord);

	glBindBuffer(GL_ARRAY_BUFFER, bufferID);
	glVertexAttribPointer(GLRenderer::CurrentShader->LocPosition,
		3,
		GL_FLOAT,
		GL_FALSE,
		sizeof(float) * 5,
		(GLvoid*)0);
	glVertexAttribPointer(GLRenderer::CurrentShader->LocTexCoord,
		2,
		GL_FLOAT,
		GL_FALSE,
		sizeof(float) * 5,
		(GLvoid*)12);
	glDrawArrays(GL_TRIANGLES, 0, vertexCount);
	CHECK_GL();

	// glDisableVertexAttribArray(GLRenderer::CurrentShader->LocTexCoord);
}

// Texture drawing functions
void GLRenderer::DrawTexture(Texture* texture,
	float sx,
	float sy,
	float sw,
	float sh,
	float x,
	float y,
	float w,
	float h,
	int paletteID) {
	x *= RetinaScale;
	y *= RetinaScale;
	w *= RetinaScale;
	h *= RetinaScale;
	GL_DrawTexture(texture, sx, sy, sw, sh, x, y, w, h, paletteID);
}
void GLRenderer::DrawSprite(ISprite* sprite,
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
	if (Graphics::SpriteRangeCheck(sprite, animation, frame)) {
		return;
	}

	// Sprite.SetFrameOffsetX/Y changed a frame since its position was buffered
	if (sprite->FrameBufferDirty) {
		sprite->RefreshGraphicsID();
	}

	AnimFrame animframe = sprite->Animations[animation].Frames[frame];
	Graphics::Save();
	Graphics::Translate(x, y, 0.0f);
	Graphics::Rotate(0.0f, 0.0f, rotation);
	Graphics::Scale(scaleW, scaleH, 0.0f);

	Texture* texture = sprite->Spritesheets[animframe.SheetNumber];
	GL_Predraw(texture, paletteID);
	GL_SetSpriteData(texture, animframe.X, animframe.Y, animframe.Width, animframe.Height);
	GL_DrawTextureBuffered(sprite->ID, animframe.BufferOffset, ((int)flipY << 1) | (int)flipX);

	Graphics::Restore();
}
void GLRenderer::DrawSpritePart(ISprite* sprite,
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
	AnimFrame animframe = sprite->Animations[animation].Frames[frame];
	if (sx == animframe.Width) {
		return;
	}
	if (sy == animframe.Height) {
		return;
	}

	float fX = flipX ? -1.0 : 1.0;
	float fY = flipY ? -1.0 : 1.0;
	if (sw >= animframe.Width - sx) {
		sw = animframe.Width - sx;
	}
	if (sh >= animframe.Height - sy) {
		sh = animframe.Height - sy;
	}

	Graphics::Save();
	Graphics::Translate(x, y, 0.0f);
	Graphics::Rotate(0.0f, 0.0f, rotation);
	Graphics::Scale(scaleW, scaleH, 0.0f);

	GL_DrawTexture(sprite->Spritesheets[animframe.SheetNumber], animframe.X + sx, animframe.Y + sy, sw, sh, fX * (sx + animframe.OffsetX) * RetinaScale, fY * (sy + animframe.OffsetY) * RetinaScale, fX * sw * RetinaScale, fY * sh * RetinaScale, paletteID, GL_SPRITE_UV_INSET);

	Graphics::Restore();
}

// Texture batching functions
void GLRenderer::BeginTextureBatching() {
	GL_TextureBatchingEnabled = true;

	GL_CurrentTextureBatch.TexturePtr = nullptr;
	GL_CurrentTextureBatch.PaletteID = 0;
	GL_CurrentTextureBatch.Data.clear();

	glBindBuffer(GL_ARRAY_BUFFER, 0);
}
void GL_DrawTextureBatch() {
	GL_TextureBatchState* batch = &GL_CurrentTextureBatch;
	if (batch->Data.size() == 0) {
		return;
	}

	void* data = batch->Data.data();

	GL_Predraw(batch->TexturePtr, batch->PaletteID, false);

	glVertexAttribPointer(GLRenderer::CurrentShader->LocPosition,
		2,
		GL_FLOAT,
		GL_FALSE,
		sizeof(GL_AnimFrameVert),
		data);
	glVertexAttribPointer(GLRenderer::CurrentShader->LocTexCoord,
		2,
		GL_FLOAT,
		GL_FALSE,
		sizeof(GL_AnimFrameVert),
		(char*)data + offsetof(GL_AnimFrameVert, u));

	glDrawArrays(GL_TRIANGLES, 0, batch->Data.size());

	batch->Data.clear();
}
void GL_BatchTexture(Texture* texture,
	float sx,
	float sy,
	float sw,
	float sh,
	float x,
	float y,
	float w,
	float h,
	int paletteID) {
	GL_TextureBatchState* batch = &GL_CurrentTextureBatch;
	if (batch->TexturePtr != texture || batch->PaletteID != paletteID) {
		GL_DrawTextureBatch();

		batch->TexturePtr = texture;
		batch->PaletteID = paletteID;
	}

	float ffU0 = (sx + GL_SPRITE_UV_INSET) / (float)texture->Width;
	float ffV0 = (sy + GL_SPRITE_UV_INSET) / (float)texture->Height;
	float ffU1 = (sx + sw - GL_SPRITE_UV_INSET) / (float)texture->Width;
	float ffV1 = (sy + sh - GL_SPRITE_UV_INSET) / (float)texture->Height;

	batch->Data.push_back(GL_AnimFrameVert{x, y, ffU0, ffV0});
	batch->Data.push_back(GL_AnimFrameVert{x + w, y, ffU1, ffV0});
	batch->Data.push_back(GL_AnimFrameVert{x, y + h, ffU0, ffV1});

	batch->Data.push_back(GL_AnimFrameVert{x + w, y, ffU1, ffV0});
	batch->Data.push_back(GL_AnimFrameVert{x, y + h, ffU0, ffV1});
	batch->Data.push_back(GL_AnimFrameVert{x + w, y + h, ffU1, ffV1});
}
void GLRenderer::BatchRectangleFill(float x, float y, float w, float h, float r, float g, float b, float a) {
	GL_TextureBatchState* batch = &GL_CurrentTextureBatch;

	bool change = batch->TexturePtr != nullptr;
	if (r != Graphics::BlendColors[0]) {
		change = true;
	}
	if (g != Graphics::BlendColors[1]) {
		change = true;
	}
	if (b != Graphics::BlendColors[2]) {
		change = true;
	}
	if (a != Graphics::BlendColors[3]) {
		change = true;
	}

	if (change) {
		GL_DrawTextureBatch();

		Graphics::BlendColors[0] = r;
		Graphics::BlendColors[1] = g;
		Graphics::BlendColors[2] = b;
		Graphics::BlendColors[3] = a;

		batch->TexturePtr = nullptr;
		batch->PaletteID = 0;
	}

	batch->Data.push_back(GL_AnimFrameVert{x, y, 0.0, 0.0});
	batch->Data.push_back(GL_AnimFrameVert{x + w, y, 1.0, 0.0});
	batch->Data.push_back(GL_AnimFrameVert{x, y + h, 0.0, 1.0});

	batch->Data.push_back(GL_AnimFrameVert{x + w, y, 1.0, 0.0});
	batch->Data.push_back(GL_AnimFrameVert{x, y + h, 0.0, 1.0});
	batch->Data.push_back(GL_AnimFrameVert{x + w, y + h, 1.0, 1.0});
}
void GLRenderer::BatchSprite(ISprite* sprite,
	int animation,
	int frame,
	float x,
	float y,
	bool flipX,
	bool flipY,
	float scaleW,
	float scaleH,
	int paletteID) {
	float fX = flipX ? -1.0 : 1.0;
	float fY = flipY ? -1.0 : 1.0;

	AnimFrame animframe = sprite->Animations[animation].Frames[frame];
	GL_BatchTexture(sprite->Spritesheets[animframe.SheetNumber],
		animframe.X,
		animframe.Y,
		animframe.Width,
		animframe.Height,
		x + (fX * animframe.OffsetX),
		y + (fY * animframe.OffsetY),
		fX * animframe.Width * scaleW,
		fY * animframe.Height * scaleH,
		paletteID);
}
void GLRenderer::BatchSpritePart(ISprite* sprite,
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
	int paletteID) {
	AnimFrame animframe = sprite->Animations[animation].Frames[frame];
	if (sx == animframe.Width) {
		return;
	}
	if (sy == animframe.Height) {
		return;
	}

	float fX = flipX ? -1.0 : 1.0;
	float fY = flipY ? -1.0 : 1.0;
	if (sw >= animframe.Width - sx) {
		sw = animframe.Width - sx;
	}
	if (sh >= animframe.Height - sy) {
		sh = animframe.Height - sy;
	}

	GL_BatchTexture(sprite->Spritesheets[animframe.SheetNumber],
		animframe.X + sx,
		animframe.Y + sy,
		sw,
		sh,
		x + (fX * (sx + animframe.OffsetX)),
		y + (fY * (sy + animframe.OffsetY)),
		fX * sw * scaleW,
		fY * sh * scaleH,
		paletteID);
}
void GLRenderer::FinishTextureBatching() {
	if (GL_TextureBatchingEnabled) {
		GL_DrawTextureBatch();
	}

	GL_TextureBatchingEnabled = false;
}

// 3D drawing functions
void GLRenderer::DrawPolygon3D(void* data,
	int vertexCount,
	int vertexFlag,
	Texture* texture,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	PolygonRenderer* renderer = GL_GetPolygonRenderer();
	if (renderer != nullptr) {
		renderer->ModelMatrix = modelMatrix;
		renderer->NormalMatrix = normalMatrix;
		renderer->DrawPolygon3D((VertexAttribute*)data, vertexCount, vertexFlag, texture);
	}
}
void GLRenderer::DrawSceneLayer3D(void* layer,
	int sx,
	int sy,
	int sw,
	int sh,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	PolygonRenderer* renderer = GL_GetPolygonRenderer();
	if (renderer != nullptr) {
		renderer->ModelMatrix = modelMatrix;
		renderer->NormalMatrix = normalMatrix;
		renderer->DrawSceneLayer3D((TileLayer*)layer, sx, sy, sw, sh);
	}
}
void GLRenderer::DrawModel(void* inModel,
	Uint16 animation,
	Uint32 frame,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	PolygonRenderer* renderer = GL_GetPolygonRenderer();
	if (renderer != nullptr) {
		renderer->ModelMatrix = modelMatrix;
		renderer->NormalMatrix = normalMatrix;
		renderer->DrawModel((IModel*)inModel, animation, frame);
	}
}
void GLRenderer::DrawModelSkinned(void* inModel,
	Uint16 armature,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	PolygonRenderer* renderer = GL_GetPolygonRenderer();
	if (renderer != nullptr) {
		renderer->ModelMatrix = modelMatrix;
		renderer->NormalMatrix = normalMatrix;
		renderer->DrawModelSkinned((IModel*)inModel, armature);
	}
}
void GLRenderer::DrawVertexBuffer(Uint32 vertexBufferIndex,
	Matrix4x4* modelMatrix,
	Matrix4x4* normalMatrix) {
	if (Graphics::CurrentScene3D < 0 || vertexBufferIndex >= MAX_VERTEX_BUFFERS) {
		return;
	}

	Scene3D* scene = &Graphics::Scene3Ds[Graphics::CurrentScene3D];
	if (!scene->Initialized) {
		return;
	}

	VertexBuffer* vertexBuffer = Graphics::VertexBuffers[vertexBufferIndex];
	if (!vertexBuffer || !vertexBuffer->FaceCount || !vertexBuffer->VertexCount) {
		return;
	}

	polyRenderer.ScenePtr = scene;
	polyRenderer.VertexBuf = vertexBuffer;
	polyRenderer.DoProjection = false;
	polyRenderer.DoClipping = false;
	polyRenderer.ModelMatrix = modelMatrix;
	polyRenderer.NormalMatrix = normalMatrix;
	polyRenderer.DrawMode = scene->DrawMode;
	polyRenderer.FaceCullMode = scene->FaceCullMode;
	polyRenderer.CurrentColor = ColorUtils::ToRGBA(Graphics::BlendColors);
	polyRenderer.DrawVertexBuffer();

	GL_VertexBuffer* driverData = (GL_VertexBuffer*)vertexBuffer->DriverData;
	driverData->Changed = true;

	driverData = (GL_VertexBuffer*)scene->Buffer->DriverData;
	driverData->Changed = true;
}
void GLRenderer::BindVertexBuffer(Uint32 vertexBufferIndex) {}
void GLRenderer::UnbindVertexBuffer() {}
void GLRenderer::ClearScene3D(Uint32 sceneIndex) {
	Scene3D* scene = &Graphics::Scene3Ds[sceneIndex];
	GL_VertexBuffer* driverData = (GL_VertexBuffer*)scene->Buffer->DriverData;
	driverData->Changed = true;
}
void GLRenderer::DrawScene3D(Uint32 sceneIndex, Uint32 drawMode) {
	if (sceneIndex >= MAX_3D_SCENES) {
		return;
	}

	Scene3D* scene = &Graphics::Scene3Ds[sceneIndex];
	if (!scene->Initialized) {
		return;
	}

	View* currentView = Graphics::CurrentView;
	if (!currentView) {
		return;
	}

	VertexBuffer* vertexBuffer = scene->Buffer;
	GL_VertexBuffer* driverData = (GL_VertexBuffer*)vertexBuffer->DriverData;

	bool useBatching = ((scene->DrawMode | drawMode) & DrawMode_PrimitiveMask) != DrawMode_LINES;
	bool remakeVtxIdxBuf = false;
	bool driverDataChanged = driverData->Changed;
	if (driverDataChanged) {
		GL_UpdateVertexBuffer(scene, vertexBuffer, drawMode, useBatching);
		driverData->Changed = false;
		remakeVtxIdxBuf = true;
	}

	size_t numFaces = driverData->Faces->size();
	if (numFaces == 0) {
		return;
	}

	GL_Predraw(NULL);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glEnable(GL_POLYGON_SMOOTH);
	}
#endif

	// glPointSize(scene->PointSize);

	Matrix4x4 projMat = scene->ProjectionMatrix;
	Matrix4x4 viewMat = scene->ViewMatrix;
	Matrix4x4 modelMat;

	Matrix4x4* out = Graphics::ModelMatrix;
	float cx = (float)(out->Values[12] - currentView->X) / currentView->Width;
	float cy = (float)(out->Values[13] - currentView->Y) / currentView->Height;

	Matrix4x4 identity;
	Matrix4x4::Identity(&identity);
	modelMat = identity;

	if ((scene->DrawMode | drawMode) & DrawMode_ORTHOGRAPHIC) {
		float flipY = currentView->UseDrawTarget ? 1.0f : -1.0f;
		Matrix4x4::Identity(&projMat);
		projMat.Values[0] = 2.0f / currentView->Width;
		projMat.Values[5] = -flipY * 2.0f / currentView->Height;
		projMat.Values[10] = -1.0f / 32768.0f;
		projMat.Values[12] = -std::floor(currentView->X) * 2.0f / currentView->Width - 1.0f;
		projMat.Values[13] = -flipY * (std::floor(currentView->Y) * 2.0f / currentView->Height + 1.0f);
	}
	else {
		Matrix4x4::Translate(&identity, &identity, cx, cy, 0.0f);
		if (currentView->UseDrawTarget) {
			Matrix4x4::Scale(&identity, &identity, 1.0f, -1.0f, 1.0f);
		}
		Matrix4x4::Multiply(&projMat, &identity, &projMat);
	}

	// should transpose this
	Matrix4x4::Transpose(&viewMat);

	// Prepare the shader now
	Uint32 shaderFeatures = SHADER_FEATURE_MATERIALS | SHADER_FEATURE_VERTEXCOLORS;
	GL_SetShader(GLRenderer::ShaderShape->Get(shaderFeatures));
	GL_SetProjectionMatrix(&projMat);
	GL_SetViewMatrix(&viewMat);
	GL_SetModelMatrix(&modelMat);

	// Begin drawing
	GL_State state = {0};

	GLenum cullWindingOrder = currentView->UseDrawTarget ? GL_CCW : GL_CW;

#ifdef HAVE_GL_PERFSTATS
	GL_PerfStats perf = {0};
	PERF_START(perf);
#endif

	GLRenderer::SetDepthTesting(true);

	// Draw it all in one go if we can
	if (useBatching && driverData->UseVertexIndices) {
		GL_UpdateStateFromFace(state, (*driverData->Faces)[0], scene, cullWindingOrder);
		GL_SetState(state, driverData, &projMat, &viewMat, &modelMat);
		PERF_STATE_CHANGE(perf);

		size_t numBatches = driverData->VertexIndexList.size();
		for (size_t i = 0; i < numBatches; i++) {
			GL_SetVertexAttribPointers((*driverData->Entries)[i], false);
			GL_DrawBatchedScene3D(driverData,
				driverData->VertexIndexList[i],
				state.PrimitiveType,
				remakeVtxIdxBuf);
			PERF_DRAW_CALL(perf);
		}
	}
	else {
		GL_State lastStateCMP = {0};
		lastStateCMP.VertexAtrribs = NULL;
		GL_State lastState = {0};
		GL_Scene3DBatch batch = {0};

		batch.VertexIndices.clear();

		for (size_t f = 0; f < numFaces; f++) {
			bool stateChanged = false;

			GL_VertexBufferFace& face = (*driverData->Faces)[f];
			GL_UpdateStateFromFace(state, face, scene, cullWindingOrder);

			// Force a state change if this is the first
			// face
			if (f == 0) {
				memcpy(&lastState, &state, sizeof(GL_State));
				GL_SetState(state, driverData, &projMat, &viewMat, &modelMat);
				PERF_STATE_CHANGE(perf);
			}
			else if (memcmp(&lastState, &state, sizeof(GL_State))) {
				stateChanged = true;
			}

			bool didDraw = false;

			if (useBatching) {
				if (stateChanged) {
					// the most common state change
					// is ONLY a texture change.
					// check it and cull mode, save
					// a round trip
					if (GL_ActiveCullMode != lastState.CullMode) {
						glCullFace(GL_ActiveCullMode = lastState.CullMode);
					}

					lastStateCMP.CullMode = lastState.CullMode;
					lastStateCMP.TexturePtr = lastState.TexturePtr;
					if (memcmp(&lastState, &lastStateCMP, sizeof(GL_State))) {
						GL_SetState(lastState,
							driverData,
							&projMat,
							&viewMat,
							&modelMat,
							lastStateCMP.VertexAtrribs == NULL
								? NULL
								: &lastStateCMP);
						PERF_STATE_CHANGE(perf);
					}
					else {
						// literally just a texture change, rebind it
						GL_BindTexture(lastState.TexturePtr, GL_REPEAT);
					}

					// Draw the current batch, then start the next
					if (batch.ShouldDraw) {
						GL_DrawBatchedScene3D(driverData,
							&batch.VertexIndices,
							lastState.PrimitiveType,
							true);
						PERF_DRAW_CALL(perf);
						batch.VertexIndices.clear();
						didDraw = true;
					}
				}

				// Push this face's vertex indices
				for (unsigned i = 0; i < 3; i++) {
					batch.VertexIndices.push_back(face.VertexIndices[i]);
				}

				batch.ShouldDraw = true;
			}
			else {
				// Just draw the face right away if not
				// batching
				if (stateChanged) {
					GL_SetState(lastState,
						driverData,
						&projMat,
						&viewMat,
						&modelMat,
						lastStateCMP.VertexAtrribs == NULL ? NULL
										   : &lastStateCMP);
					PERF_STATE_CHANGE(perf);
				}
				didDraw = true;

				glDrawArrays(
					state.PrimitiveType, face.VertexIndex, face.NumVertices);
				CHECK_GL();
				PERF_DRAW_CALL(perf);
			}

			// Remember the current state
			if (stateChanged) {
				memcpy(&lastStateCMP, &lastState, sizeof(GL_State));
				memcpy(&lastState, &state, sizeof(GL_State));
			}

			// If this is the last face and the batch was
			// already drawn, then nothing more needs to be
			if (f == numFaces - 1 && didDraw) {
				batch.ShouldDraw = false;
			}
		}

		// Draw the last remaining batch
		if (batch.ShouldDraw) {
			if (GL_ActiveCullMode != lastState.CullMode) {
				glCullFace(GL_ActiveCullMode = lastState.CullMode);
			}

			lastStateCMP.CullMode = lastState.CullMode;
			lastStateCMP.TexturePtr = lastState.TexturePtr;
			if (memcmp(&lastState, &lastStateCMP, sizeof(GL_State))) {
				GL_SetState(lastState,
					driverData,
					&projMat,
					&viewMat,
					&modelMat,
					lastStateCMP.VertexAtrribs == NULL ? NULL : &lastStateCMP);
				PERF_STATE_CHANGE(perf);
			}
			else {
				// literally just a texture change, rebind it
				GL_BindTexture(lastState.TexturePtr, GL_REPEAT);
			}

			GL_DrawBatchedScene3D(
				driverData, &batch.VertexIndices, state.PrimitiveType, true);
			PERF_DRAW_CALL(perf);
		}
	}

#ifdef HAVE_GL_PERFSTATS
	PERF_END(perf);

	Log::Print(Log::LOG_VERBOSE, "Frame %d:", Graphics::CurrentFrame);
	Log::Print(Log::LOG_VERBOSE, "  Scene 3D %d:", sceneIndex);
	Log::Print(Log::LOG_VERBOSE, "  - Draw calls: %d", perf.DrawCalls);
	Log::Print(Log::LOG_VERBOSE, "  - State changes: %d", perf.StateChanges);
	Log::Print(Log::LOG_VERBOSE,
		"  - Updated vertex buffer: %s",
		driverDataChanged ? "Yes" : "No");
	Log::Print(Log::LOG_VERBOSE, "  - Time taken: %3.3f ms", perf.Time);
#endif

	GL_Predraw(NULL);

#ifdef GL_SUPPORTS_SMOOTHING
	if (Graphics::SmoothFill) {
		glDisable(GL_POLYGON_SMOOTH);
	}
#endif

	// glPointSize(1.0f);
	glDisable(GL_CULL_FACE);
	glDepthMask(GL_TRUE);
	glFrontFace(GL_CCW);

	GLRenderer::SetDepthTesting(Graphics::UseDepthTesting);
}

void* GLRenderer::CreateVertexBuffer(Uint32 maxVertices) {
	VertexBuffer* vtxBuf = new VertexBuffer(maxVertices);
	vtxBuf->DriverData =
		Memory::TrackedCalloc("VertexBuffer::DriverData", 1, sizeof(GL_VertexBuffer));

	GL_VertexBuffer* driverData = (GL_VertexBuffer*)vtxBuf->DriverData;

	GL_ReallocVertexBuffer(driverData, maxVertices);

	driverData->Changed = true;
	driverData->VertexIndexList.clear();
	driverData->UseVertexIndices = false;

	return (void*)vtxBuf;
}
void GLRenderer::DeleteVertexBuffer(void* vtxBuf) {
	VertexBuffer* vertexBuffer = (VertexBuffer*)vtxBuf;
	GL_VertexBuffer* driverData = (GL_VertexBuffer*)vertexBuffer->DriverData;
	if (driverData) {
		GL_DeleteVertexIndexList(driverData);

		for (size_t e = 0; e < driverData->Entries->size(); e++) {
			Memory::Free((*driverData->Entries)[e]);
		}

		if (driverData->VertexIndexBuffer) {
			Memory::Free(driverData->VertexIndexBuffer);
		}

		delete driverData->Entries;
		delete driverData->Faces;

		Memory::Free(driverData);
	}

	delete vertexBuffer;
}
void GLRenderer::MakeFrameBufferID(ISprite* sprite) {
	float fX[4], fY[4];
	fX[0] = 1.0;
	fY[0] = 1.0;
	fX[1] = -1.0;
	fY[1] = 1.0;
	fX[2] = 1.0;
	fY[2] = -1.0;
	fX[3] = -1.0;
	fY[3] = -1.0;

	GL_AnimFrameVert vertices[16];

	if (sprite->ID == 0) {
		glGenBuffers(1, (GLuint*)&sprite->ID);
	}
	glBindBuffer(GL_ARRAY_BUFFER, sprite->ID);
	glBufferData(GL_ARRAY_BUFFER, sizeof(vertices) * sprite->FrameCount, NULL, GL_STATIC_DRAW);
	CHECK_GL();

	size_t fc = 0;
	for (size_t a = 0; a < sprite->Animations.size(); ++a) {
		for (size_t i = 0; i < sprite->Animations[a].Frames.size(); ++i) {
			AnimFrame* frame = &sprite->Animations[a].Frames[i];
			GL_AnimFrameVert* vert = &vertices[0];

			if (frame->SheetNumber >= sprite->Spritesheets.size()) {
				continue;
			}

			float ffU0 = 0.0f;
			float ffV0 = 0.0f;
			float ffU1 = 0.0f;
			float ffV1 = 0.0f;

			if (sprite->Spritesheets[frame->SheetNumber] != nullptr) {
				float texWidth = sprite->Spritesheets[frame->SheetNumber]->Width;
				float texHeight = sprite->Spritesheets[frame->SheetNumber]->Height;

				ffU0 = (frame->X + GL_SPRITE_UV_INSET) / texWidth;
				ffV0 = (frame->Y + GL_SPRITE_UV_INSET) / texHeight;
				ffU1 = (frame->X + frame->Width - GL_SPRITE_UV_INSET) / texWidth;
				ffV1 = (frame->Y + frame->Height - GL_SPRITE_UV_INSET) / texHeight;
			}

			float _fX, _fY, ffX0, ffY0, ffX1, ffY1;
			for (int f = 0; f < 4; f++) {
				_fX = fX[f];
				_fY = fY[f];
				ffX0 = _fX * frame->OffsetX;
				ffY0 = _fY * frame->OffsetY;
				ffX1 = _fX * (frame->OffsetX + frame->Width);
				ffY1 = _fY * (frame->OffsetY + frame->Height);
				vert[0] = GL_AnimFrameVert{ffX0, ffY0, ffU0, ffV0};
				vert[1] = GL_AnimFrameVert{ffX1, ffY0, ffU1, ffV0};
				vert[2] = GL_AnimFrameVert{ffX0, ffY1, ffU0, ffV1};
				vert[3] = GL_AnimFrameVert{ffX1, ffY1, ffU1, ffV1};
				vert += 4;
			}

			frame->BufferOffset = fc++ * sizeof(vertices);
			glBufferSubData(
				GL_ARRAY_BUFFER, frame->BufferOffset, sizeof(vertices), vertices);
		}
	}

	CHECK_GL();
}
void GLRenderer::DeleteFrameBufferID(ISprite* sprite) {
	if (sprite->ID) {
		glDeleteBuffers(1, (GLuint*)&sprite->ID);
		sprite->ID = 0;
	}
}
void GLRenderer::DrawBufferedTileLayer(TileLayer* layer) {
	bool usePaletteIndexLines = Graphics::UsePaletteIndexLines && layer->UsePaletteIndexLines;

	if (layer->RemakeTileBuffers) {
		MakeLayerTileBuffers(layer);
		layer->RemakeTileBuffers = false;
	}

	for (size_t i = 0; i < layer->TileBuffers.size(); i++) {
		LayerTileBuffers* batch = layer->TileBuffers[i];

		int paletteID;
		if (usePaletteIndexLines) {
			paletteID = PALETTE_INDEX_TABLE_ID;
		}
		else {
			paletteID = Scene::Tilesets[i].PaletteID;
		}

		for (std::unordered_map<Texture*, LayerTextureBatch>::iterator it = batch->TextureBatches.begin();
			it != batch->TextureBatches.end();
			it++) {
			GL_Predraw(it->first, paletteID, false);

			glBindBuffer(GL_ARRAY_BUFFER, it->second.BufferID);
			glVertexAttribPointer(GLRenderer::CurrentShader->LocPosition,
				2,
				GL_FLOAT,
				GL_FALSE,
				sizeof(GL_AnimFrameVert),
				nullptr);
			glVertexAttribPointer(GLRenderer::CurrentShader->LocTexCoord,
				2,
				GL_FLOAT,
				GL_FALSE,
				sizeof(GL_AnimFrameVert),
				(void*)(offsetof(GL_AnimFrameVert, u)));

			glDrawArrays(GL_TRIANGLES, 0, it->second.NumTiles * 6);
			CHECK_GL();
		}
	}
}

static void GL_MakeBatchedTileData(GL_AnimFrameVert* vert, AnimFrame* frame, float tileX, float tileY, bool flipX, bool flipY, float textureWidth, float textureHeight) {
	float ffU0 = frame->X / textureWidth;
	float ffV0 = frame->Y / textureHeight;
	float ffU1 = (frame->X + frame->Width) / textureWidth;
	float ffV1 = (frame->Y + frame->Height) / textureHeight;

	float fX = flipX ? -1.0 : 1.0;
	float fY = flipY ? -1.0 : 1.0;

	float ffX0 = tileX + (frame->OffsetX * fX);
	float ffY0 = tileY + (frame->OffsetY * fY);
	float ffX1 = tileX + ((frame->OffsetX + frame->Width) * fX);
	float ffY1 = tileY + ((frame->OffsetY + frame->Height) * fY);

	vert[0] = GL_AnimFrameVert{ffX0, ffY0, ffU0, ffV0};
	vert[1] = GL_AnimFrameVert{ffX1, ffY0, ffU1, ffV0};
	vert[2] = GL_AnimFrameVert{ffX0, ffY1, ffU0, ffV1};
	vert[3] = GL_AnimFrameVert{ffX1, ffY0, ffU1, ffV0};
	vert[4] = GL_AnimFrameVert{ffX0, ffY1, ffU0, ffV1};
	vert[5] = GL_AnimFrameVert{ffX1, ffY1, ffU1, ffV1};
}

void GLRenderer::MakeLayerTileBuffers(TileLayer* layer) {
	DeleteLayerTileBuffers(layer);

	layer->TileBufferIndexes = (size_t*)Memory::TrackedMalloc("GLRenderer::MakeTileLayerBuffers.layer.TileBufferIndexes", layer->WidthData * layer->HeightData * sizeof(size_t));
	if (!layer->TileBufferIndexes) {
		return;
	}

	for (size_t i = 0; i < Scene::Tilesets.size(); i++) {
		layer->TileBuffers.push_back(new LayerTileBuffers());
	}

	for (int yy = 0; yy < layer->Height; yy++) {
		for (int xx = 0; xx < layer->Width; xx++) {
			size_t tileIndex = xx + (yy << layer->WidthInBits);
			int tileID = layer->Tiles[tileIndex] & TILE_IDENT_MASK;
			if (tileID == Scene::EmptyTile || (size_t)tileID >= Scene::TileSpriteInfos.size()) {
				layer->TileBufferIndexes[tileIndex] = SIZE_MAX;
				continue;
			}

			TileSpriteInfo info = Scene::TileSpriteInfos[tileID];
			if (info.IsAnimated) {
				layer->TileBufferIndexes[tileIndex] = SIZE_MAX;
				continue;
			}

			int animIndex = info.AnimationIndex;
			int frameIndex = info.FrameIndex;
			ISprite* sprite = info.Sprite;
			AnimFrame& frame = sprite->Animations[animIndex].Frames[frameIndex];
			Texture* texture = sprite->Spritesheets[frame.SheetNumber];

			LayerTileBuffers* batch = layer->TileBuffers[info.TilesetID];
			if (batch->TextureBatches.count(texture) == 0) {
				LayerTextureBatch texBatch;
				glGenBuffers(1, (GLuint*)&texBatch.BufferID);
				batch->TextureBatches[texture] = texBatch;
			}

			layer->TileBufferIndexes[tileIndex] = batch->TextureBatches[texture].NumTiles;
			batch->TextureBatches[texture].NumTiles++;
		}
	}

#define VERT_BUF_SIZE(numTiles) ((numTiles) * sizeof(GL_AnimFrameVert) * 6)

	for (size_t i = 0; i < layer->TileBuffers.size(); i++) {
		LayerTileBuffers* batch = layer->TileBuffers[i];

		for (std::unordered_map<Texture*, LayerTextureBatch>::iterator it = batch->TextureBatches.begin();
			it != batch->TextureBatches.end();
			it++) {
			GL_AnimFrameVert* data = (GL_AnimFrameVert*)Memory::TrackedMalloc("GLRenderer::MakeTileLayerBuffer.data",
			    VERT_BUF_SIZE(it->second.NumTiles));
			if (!data) {
				DeleteLayerTileBuffers(layer);
				return;
			}

			it->second.Data = data;
			it->second.NumTiles = 0;
		}
	}

	Uint32 lastBoundBuffer = 0;

	for (int yy = 0; yy < layer->Height; yy++) {
		for (int xx = 0; xx < layer->Width; xx++) {
			int tile = layer->Tiles[xx + (yy << layer->WidthInBits)];
			int tileID = tile & TILE_IDENT_MASK;
			if (tileID == Scene::EmptyTile || (size_t)tileID >= Scene::TileSpriteInfos.size()) {
				continue;
			}

			float tileX = (xx * Scene::TileWidth) + (Scene::TileWidth / 2);
			float tileY = (yy * Scene::TileHeight) + (Scene::TileHeight / 2);

			bool flipX = (tile & TILE_FLIPX_MASK) != 0;
			bool flipY = (tile & TILE_FLIPY_MASK) != 0;

			TileSpriteInfo info = Scene::TileSpriteInfos[tileID];
			if (info.IsAnimated) {
				continue;
			}

			ISprite* sprite = info.Sprite;
			int animIndex = info.AnimationIndex;
			int frameIndex = info.FrameIndex;

			AnimFrame* frame = &sprite->Animations[animIndex].Frames[frameIndex];
			Texture* texture = sprite->Spritesheets[frame->SheetNumber];

			LayerTileBuffers* batch = layer->TileBuffers[info.TilesetID];
			LayerTextureBatch& texBatch = batch->TextureBatches[texture];

			GL_AnimFrameVert* data = (GL_AnimFrameVert*)texBatch.Data;
			GL_AnimFrameVert* vert = &data[texBatch.NumTiles * 6];
			GL_MakeBatchedTileData(vert, frame, tileX, tileY, flipX, flipY, texture->Width, texture->Height);

			if (texBatch.BufferID != lastBoundBuffer) {
				glBindBuffer(GL_ARRAY_BUFFER, texBatch.BufferID);
				lastBoundBuffer = texBatch.BufferID;
			}

			texBatch.NumTiles++;
		}
	}

	for (size_t i = 0; i < layer->TileBuffers.size(); i++) {
		LayerTileBuffers* batch = layer->TileBuffers[i];

		for (std::unordered_map<Texture*, LayerTextureBatch>::iterator it = batch->TextureBatches.begin();
			it != batch->TextureBatches.end();
			it++) {
			glBindBuffer(GL_ARRAY_BUFFER, it->second.BufferID);
			glBufferData(GL_ARRAY_BUFFER, VERT_BUF_SIZE(it->second.NumTiles), it->second.Data, GL_DYNAMIC_DRAW);

			Memory::Free(it->second.Data);
			it->second.Data = nullptr;
		}
	}

#undef VERT_BUF_SIZE

	CHECK_GL();

	layer->UsingTileBuffers = true;
}
void GLRenderer::DeleteLayerTileBuffers(TileLayer* layer) {
	if (!layer->UsingTileBuffers) {
		return;
	}

	for (size_t i = 0; i < layer->TileBuffers.size(); i++) {
		LayerTileBuffers* batch = layer->TileBuffers[i];
		if (batch) {
			for (std::unordered_map<Texture*, LayerTextureBatch>::iterator it = batch->TextureBatches.begin();
				it != batch->TextureBatches.end();
				it++) {
				glDeleteBuffers(1, (GLuint*)&it->second.BufferID);
				Memory::Free(it->second.Data);
			}

			delete batch;
		}
	}

	layer->TileBuffers.clear();
	layer->UsingTileBuffers = false;

	Memory::Free(layer->TileBufferIndexes);
	layer->TileBufferIndexes = nullptr;
}

void GLRenderer::RefreshTileBuffersForTileset(TileLayer* layer, size_t tilesetIndex) {
	GL_AnimFrameVert vert[6];

	if (!layer->UsingTileBuffers) {
		return;
	}

	LayerTileBuffers* batch = nullptr;
	if (tilesetIndex >= layer->TileBuffers.size()) {
		batch = new LayerTileBuffers();
		layer->TileBuffers.resize(Scene::Tilesets.size(), nullptr);
		layer->TileBuffers[tilesetIndex] = batch;
	}
	else {
		batch = layer->TileBuffers[tilesetIndex];
		batch->TextureBatches.clear();
	}

	for (int yy = 0; yy < layer->Height; yy++) {
		for (int xx = 0; xx < layer->Width; xx++) {
			size_t tileIndex = xx + (yy << layer->WidthInBits);
			int tileID = layer->Tiles[tileIndex] & TILE_IDENT_MASK;
			if (tileID == Scene::EmptyTile || (size_t)tileID >= Scene::TileSpriteInfos.size()) {
				layer->TileBufferIndexes[tileIndex] = SIZE_MAX;
				continue;
			}

			TileSpriteInfo info = Scene::TileSpriteInfos[tileID];
			if (info.TilesetID != tilesetIndex || info.IsAnimated) {
				continue;
			}

			int animIndex = info.AnimationIndex;
			int frameIndex = info.FrameIndex;
			ISprite* sprite = info.Sprite;
			AnimFrame& frame = sprite->Animations[animIndex].Frames[frameIndex];
			Texture* texture = sprite->Spritesheets[frame.SheetNumber];

			if (batch->TextureBatches.count(texture) == 0) {
				LayerTextureBatch texBatch;
				glGenBuffers(1, (GLuint*)&texBatch.BufferID);
				batch->TextureBatches[texture] = texBatch;
			}

			layer->TileBufferIndexes[tileIndex] = batch->TextureBatches[texture].NumTiles;
			batch->TextureBatches[texture].NumTiles++;
		}
	}

	for (std::unordered_map<Texture*, LayerTextureBatch>::iterator it = batch->TextureBatches.begin();
		it != batch->TextureBatches.end();
		it++) {
		glBindBuffer(GL_ARRAY_BUFFER, it->second.BufferID);
		glBufferData(GL_ARRAY_BUFFER, it->second.NumTiles * sizeof(vert), NULL, GL_DYNAMIC_DRAW);
		CHECK_GL();

		it->second.NumTiles = 0;
	}

	Uint32 lastBoundBuffer = 0;

	for (int yy = 0; yy < layer->Height; yy++) {
		for (int xx = 0; xx < layer->Width; xx++) {
			int tile = layer->Tiles[xx + (yy << layer->WidthInBits)];
			int tileID = tile & TILE_IDENT_MASK;
			if (tileID == Scene::EmptyTile || (size_t)tileID >= Scene::TileSpriteInfos.size()) {
				continue;
			}

			float tileX = (xx * Scene::TileWidth) + (Scene::TileWidth / 2);
			float tileY = (yy * Scene::TileHeight) + (Scene::TileHeight / 2);

			bool flipX = (tile & TILE_FLIPX_MASK) != 0;
			bool flipY = (tile & TILE_FLIPY_MASK) != 0;

			TileSpriteInfo info = Scene::TileSpriteInfos[tileID];
			if (info.TilesetID != tilesetIndex || info.IsAnimated) {
				continue;
			}

			ISprite* sprite = info.Sprite;
			int animIndex = info.AnimationIndex;
			int frameIndex = info.FrameIndex;

			AnimFrame* frame = &sprite->Animations[animIndex].Frames[frameIndex];
			Texture* texture = sprite->Spritesheets[frame->SheetNumber];
			LayerTextureBatch& texBatch = batch->TextureBatches[texture];

			GL_MakeBatchedTileData(vert, frame, tileX, tileY, flipX, flipY, texture->Width, texture->Height);

			if (texBatch.BufferID != lastBoundBuffer) {
				glBindBuffer(GL_ARRAY_BUFFER, texBatch.BufferID);
				lastBoundBuffer = texBatch.BufferID;
			}

			glBufferSubData(GL_ARRAY_BUFFER, texBatch.NumTiles * sizeof(vert), sizeof(vert), vert);
			texBatch.NumTiles++;
		}
	}

	CHECK_GL();
}
void GLRenderer::DeleteTileBuffersForTileset(TileLayer* layer, size_t tilesetIndex) {
	if (!layer->UsingTileBuffers || tilesetIndex >= layer->TileBuffers.size()) {
		return;
	}

	LayerTileBuffers* batch = layer->TileBuffers[tilesetIndex];
	if (batch) {
		for (std::unordered_map<Texture*, LayerTextureBatch>::iterator it = batch->TextureBatches.begin();
			it != batch->TextureBatches.end();
			it++) {
			glDeleteBuffers(1, (GLuint*)&it->second.BufferID);
		}

		delete batch;
	}

	layer->TileBuffers[tilesetIndex] = nullptr;
}

void GLRenderer::UpdateBufferedLayerTile(TileLayer* layer, int x, int y) {
	if (!layer->UsingTileBuffers || layer->RemakeTileBuffers) {
		return;
	}

	size_t tileIndex = x + (y << layer->WidthInBits);
	int tile = layer->Tiles[tileIndex];
	if ((size_t)tile >= Scene::TileSpriteInfos.size()) {
		return;
	}

	TileSpriteInfo info = Scene::TileSpriteInfos[tile & TILE_IDENT_MASK];
	if (info.IsAnimated) {
		return;
	}

	// If replacing a tile with EmptyTile, remake the tile buffers
	if (tile == Scene::EmptyTile) {
		layer->RemakeTileBuffers = true;
		return;
	}

	// If there is currently no tile in this position, remake the tile buffers
	size_t tileBufferIndex = layer->TileBufferIndexes[tileIndex];
	if (tileBufferIndex == SIZE_MAX) {
		layer->RemakeTileBuffers = true;
		return;
	}

	ISprite* sprite = info.Sprite;
	int animIndex = info.AnimationIndex;
	int frameIndex = info.FrameIndex;

	AnimFrame* frame = &sprite->Animations[animIndex].Frames[frameIndex];
	Texture* texture = sprite->Spritesheets[frame->SheetNumber];

	GL_AnimFrameVert vert[6];

	float tileX = (x * Scene::TileWidth) + (Scene::TileWidth / 2);
	float tileY = (y * Scene::TileHeight) + (Scene::TileHeight / 2);

	bool flipX = (tile & TILE_FLIPX_MASK) != 0;
	bool flipY = (tile & TILE_FLIPY_MASK) != 0;

	GL_MakeBatchedTileData(vert, frame, tileX, tileY, flipX, flipY, texture->Width, texture->Height);

	LayerTileBuffers* batch = layer->TileBuffers[info.TilesetID];
	LayerTextureBatch& texBatch = batch->TextureBatches[texture];

	glBindBuffer(GL_ARRAY_BUFFER, texBatch.BufferID);
	glBufferSubData(GL_ARRAY_BUFFER, tileBufferIndex * sizeof(vert), sizeof(vert), vert);

	CHECK_GL();
}
void GLRenderer::RefreshLayerTileAnimations(TileLayer* layer) {
	MakeLayerTileBuffers(layer);
}

void GLRenderer::SetDepthTesting(bool enable) {
	if (UseDepthTesting) {
		if (enable) {
			glEnable(GL_DEPTH_TEST);
		}
		else {
			glDisable(GL_DEPTH_TEST);
		}
	}
}

bool GLRenderer::CheckError(int line) {
	GLenum error = glGetError();
	if (error == GL_NO_ERROR) {
		return false;
	}
	const char* errstr = NULL;
	switch (error) {
	case GL_NO_ERROR:
		errstr = "no error";
		break;
	case GL_INVALID_ENUM:
		errstr = "invalid enumerant";
		break;
	case GL_INVALID_VALUE:
		errstr = "invalid value";
		break;
	case GL_INVALID_OPERATION:
		errstr = "invalid operation";
		break;
	case GL_OUT_OF_MEMORY:
		errstr = "out of memory";
		break;
#ifdef GL_STACK_OVERFLOW
	case GL_STACK_OVERFLOW:
		errstr = "stack overflow";
		break;
	case GL_STACK_UNDERFLOW:
		errstr = "stack underflow";
		break;
	case GL_TABLE_TOO_LARGE:
		errstr = "table too large";
		break;
#endif
#ifdef GL_EXT_framebuffer_object
	case GL_INVALID_FRAMEBUFFER_OPERATION_EXT:
		errstr = "invalid framebuffer operation";
		break;
#endif
#if GLU_H
	case GLU_INVALID_ENUM:
		errstr = "invalid enumerant";
		break;
	case GLU_INVALID_VALUE:
		errstr = "invalid value";
		break;
	case GLU_OUT_OF_MEMORY:
		errstr = "out of memory";
		break;
	case GLU_INCOMPATIBLE_GL_VERSION:
		errstr = "incompatible OpenGL version";
		break;
// case GLU_INVALID_OPERATION: errstr = "invalid operation"; break;
#endif
	default:
		errstr = "unknown error";
		break;
	}
	Log::Print(Log::LOG_ERROR, "OpenGL error on line %d: %s", line, errstr);
	return true;
}
#undef CHECK_GL

#endif /* USING_OPENGL */
