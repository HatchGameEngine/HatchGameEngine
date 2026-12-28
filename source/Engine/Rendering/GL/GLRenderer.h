#ifndef ENGINE_RENDERING_GL_GLRENDERER_H
#define ENGINE_RENDERING_GL_GLRENDERER_H

#include <Engine/Includes/HashMap.h>
#include <Engine/Includes/Standard.h>
#include <Engine/Includes/StandardSDL2.h>
#include <Engine/Math/Matrix4x4.h>
#include <Engine/Rendering/GL/GLShader.h>
#include <Engine/Rendering/GL/GLShaderBuilder.h>
#include <Engine/Rendering/GL/GLShaderContainer.h>
#include <Engine/Rendering/GL/Includes.h>
#include <Engine/Rendering/Texture.h>
#include <Engine/ResourceTypes/ISprite.h>
#include <Engine/Scene/SceneLayer.h>
#include <Engine/Scene/TileLayer.h>

#ifdef DEBUG
#define GL_DO_ERROR_CHECKING
#endif

#define USE_USHORT_VTXBUFFER
#define USE_PACKED_DEPTH_STENCIL_RENDERBUFFER

#define GL_SUPPORTS_MULTISAMPLING
#define GL_SUPPORTS_SMOOTHING
#define GL_SUPPORTS_RENDERBUFFER
#define GL_MONOCHROME_PIXELFORMAT GL_RED

#if GL_ES_VERSION_2_0 || GL_ES_VERSION_3_0
#define GL_ES
#undef GL_SUPPORTS_MULTISAMPLING
#undef GL_SUPPORTS_SMOOTHING
#undef GL_MONOCHROME_PIXELFORMAT
#define USE_OES_PACKED_DEPTH_STENCIL
#define GL_MONOCHROME_PIXELFORMAT GL_LUMINANCE
#endif

#ifdef USE_OES_PACKED_DEPTH_STENCIL
#define GL_DEPTH24_STENCIL8 GL_DEPTH24_STENCIL8_OES
#endif

#ifdef USE_OES_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 GL_DEPTH_COMPONENT24_OES
#endif

// #define HAVE_GL_PERFSTATS

#ifdef GL_DO_ERROR_CHECKING
#define CHECK_GL() GLRenderer::CheckError(__LINE__)
#else
#define CHECK_GL()
#endif

class GLRenderer {
public:
	static SDL_GLContext Context;
	static GLShader* CurrentShader;
	static GLShaderContainer* ShaderShape;
#ifdef GL_HAVE_YUV
	static GLShaderContainer* ShaderYUV;
#endif
	static GLint DefaultFramebuffer;
	static GLint DefaultRenderbuffer;
	static GLuint BufferCircleFill;
	static GLuint BufferCircleStroke;
	static GLuint BufferSquareFill;

	static void Init();
	static Uint32 GetWindowFlags();
	static void SetVSync(bool enabled);
	static void SetGraphicsFunctions();
	static void Dispose();
	static Texture* CreateTexture(int format, int access, Uint32 width, Uint32 height);
	static bool
	ReinitializeTexture(Texture*, int format, int access, Uint32 width, Uint32 height);
	static int LockTexture(Texture* texture, void** pixels, int* pitch);
	static int UpdateTexture(Texture* texture, SDL_Rect* src, void* pixels, int pitch);
	static int UpdateTextureYUV(Texture* texture,
		SDL_Rect* src,
		void* pixelsY,
		int pitchY,
		void* pixelsU,
		int pitchU,
		void* pixelsV,
		int pitchV);
	static void CopyTexturePixels(Texture* dest,
		int destX,
		int destY,
		Texture* src,
		int srcX,
		int srcY,
		int srcWidth,
		int srcHeight);
	static void SetTextureMinFilter(Texture* texture, int filterMode);
	static void SetTextureMagFilter(Texture* texture, int filterMode);
	static void UnlockTexture(Texture* texture);
	static void DisposeTexture(Texture* texture);
	static bool SetRenderTarget(Texture* texture);
	static void ReadFramebuffer(void* pixels, int x, int y, int width, int height);
	static void UpdateWindowSize(int width, int height);
	static void UpdateViewport();
	static void UpdateClipRect();
	static void UpdateOrtho(float left, float top, float right, float bottom);
	static void UpdatePerspective(float fovy, float aspect, float nearv, float farv);
	static void UpdateProjectionMatrix();
	static void
	MakePerspectiveMatrix(Matrix4x4* out, float fov, float near, float far, float aspect);
	static Shader* CreateShader();
	static void SetUserShader(Shader* shader);
	static int GetTextureID(void* ptr);
	static void BindTexture(Texture* texture, int textureUnit);
	static void BindTexture(int textureID, int textureUnit);
	static int GetTextureUnit();
	static void SetTextureUnit(int textureUnit);
	static int GetCurrentProgram();
	static void SetCurrentProgram(int program);
	static void SetFilter(int filter);
	static void UpdateGlobalPalette(Texture* texture);
	static void UpdatePaletteIndexTable(Texture* texture);
	static void Clear();
	static void Present();
	static void SetBlendColor(float r, float g, float b, float a);
	static void SetBlendMode(int srcC, int dstC, int srcA, int dstA);
	static void SetBlendEquation(int equ);
	static void SetTintColor(float r, float g, float b, float a);
	static void SetTintMode(int mode);
	static void SetTintEnabled(bool enabled);
	static void SetLineWidth(float n);
	static void SetStencilEnabled(bool enabled);
	static void SetStencilTestFunc(int stencilTest);
	static void SetStencilPassFunc(int stencilOp);
	static void SetStencilFailFunc(int stencilOp);
	static void SetStencilValue(int value);
	static void SetStencilMask(int mask);
	static void ClearStencil();
	static void StrokeLine(float x1, float y1, float x2, float y2);
	static void StrokeCircle(float x, float y, float rad, float thickness);
	static void StrokeEllipse(float x, float y, float w, float h);
	static void StrokeRectangle(float x, float y, float w, float h);
	static void FillCircle(float x, float y, float rad);
	static void FillEllipse(float x, float y, float w, float h);
	static void FillRectangle(float x, float y, float w, float h);
	static void FillTriangle(float x1, float y1, float x2, float y2, float x3, float y3);
	static void FillTriangleBlend(float* xc, float* yc, int* colors);
	static void FillQuad(float* xc, float* yc);
	static void FillQuadBlend(float* xc, float* yc, int* colors);
	static void
	DrawTriangle(Texture* texture, float* xc, float* yc, float* tu, float* tv, int* colors);
	static void
	DrawQuad(Texture* texture, float* xc, float* yc, float* tu, float* tv, int* colors);
	static Uint32 CreateTexturedShapeBuffer(float* data, int vertexCount);
	static void DrawTexturedShapeBuffer(Texture* texture, Uint32 bufferID, int vertexCount);
	static void DrawTexture(Texture* texture,
		float sx,
		float sy,
		float sw,
		float sh,
		float x,
		float y,
		float w,
		float h,
		int paletteID);
	static void DrawSprite(ISprite* sprite,
		int animation,
		int frame,
		float x,
		float y,
		bool flipX,
		bool flipY,
		float scaleW,
		float scaleH,
		float rotation,
		int paletteID);
	static void DrawSpritePart(ISprite* sprite,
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
		int paletteID);
	static void BeginTextureBatching();
	static void BatchRectangleFill(float x, float y, float w, float h, float r, float g, float b, float a);
	static void BatchSprite(ISprite* sprite,
		int animation,
		int frame,
		float x,
		float y,
		bool flipX,
		bool flipY,
		float scaleW,
		float scaleH,
		int paletteID);
	static void BatchSpritePart(ISprite* sprite,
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
		int paletteID);
	static void FinishTextureBatching();
	static void DrawPolygon3D(void* data,
		int vertexCount,
		int vertexFlag,
		Texture* texture,
		Matrix4x4* modelMatrix,
		Matrix4x4* normalMatrix);
	static void DrawSceneLayer3D(void* layer,
		int sx,
		int sy,
		int sw,
		int sh,
		Matrix4x4* modelMatrix,
		Matrix4x4* normalMatrix);
	static void DrawModel(void* inModel,
		Uint16 animation,
		Uint32 frame,
		Matrix4x4* modelMatrix,
		Matrix4x4* normalMatrix);
	static void DrawModelSkinned(void* inModel,
		Uint16 armature,
		Matrix4x4* modelMatrix,
		Matrix4x4* normalMatrix);
	static void
	DrawVertexBuffer(Uint32 vertexBufferIndex, Matrix4x4* modelMatrix, Matrix4x4* normalMatrix);
	static void BindVertexBuffer(Uint32 vertexBufferIndex);
	static void UnbindVertexBuffer();
	static void ClearScene3D(Uint32 sceneIndex);
	static void DrawScene3D(Uint32 sceneIndex, Uint32 drawMode);
	static void* CreateVertexBuffer(Uint32 maxVertices);
	static void DeleteVertexBuffer(void* vtxBuf);
	static void MakeFrameBufferID(ISprite* sprite);
	static void DeleteFrameBufferID(ISprite* sprite);
	static void DrawBufferedTileLayer(TileLayer* layer);
	static void MakeLayerTileBuffers(TileLayer* layer);
	static void DeleteLayerTileBuffers(TileLayer* layer);
	static void RefreshTileBuffersForTileset(TileLayer* layer, size_t tilesetIndex);
	static void DeleteTileBuffersForTileset(TileLayer* layer, size_t tilesetIndex);
	static void UpdateBufferedLayerTile(TileLayer* layer, int x, int y);
	static void RefreshLayerTileAnimations(TileLayer* layer);
	static void SetDepthTesting(bool enable);
	static bool CheckError(int line);
};

#endif /* ENGINE_RENDERING_GL_GLRENDERER_H */
