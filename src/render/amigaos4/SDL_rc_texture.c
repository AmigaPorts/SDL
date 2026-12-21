/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#include "SDL_internal.h"

#if SDL_VIDEO_RENDER_AMIGAOS4 && !SDL_RENDER_DISABLED

#include "SDL_render_compositing.h"
#include "SDL_rc_texture.h"

#include <proto/exec.h>
#include <proto/graphics.h>

#include "../../main/amigaos4/SDL_os4debug.h"

static bool
OS4_IsBlendModeSupported(SDL_BlendMode mode)
{
    switch (mode) {
    case SDL_BLENDMODE_NONE:
    case SDL_BLENDMODE_BLEND:
    case SDL_BLENDMODE_ADD:
        // dprintf("Texture blend mode: %d\n", mode);
        return true;
    default:
        dprintf("Not supported blend mode %d\n", mode);
        return false;
    }
}

bool OS4_CreateTexture(SDL_Renderer *renderer, SDL_Texture *texture, SDL_PropertiesID create_props)
{
    int bpp = 0;
    OS4_TextureData *texturedata;
    PIX_FMT format = PIXF_NONE;
    const char *reason = NULL;

    switch (texture->format) {
    case SDL_PIXELFORMAT_ARGB8888:
        format = PIXF_A8R8G8B8;
        reason = "texture";
        bpp = 32;
        break;
    case SDL_PIXELFORMAT_IYUV:
    case SDL_PIXELFORMAT_YV12:
        format = PIXF_YUV420P;
        reason = "YUV420P texture";
        bpp = 12;
        break;
    default:
        return SDL_SetError("Not supported texture format");
    }

    // dprintf("Allocation VRAM bitmap %d*%d*%d for texture\n", texture->w, texture->h, bpp);

    texturedata = SDL_calloc(1, sizeof(*texturedata));
    if (!texturedata) {
        dprintf("Failed to allocate driver data\n");
        return false;
    }

    texturedata->bitmap = OS4_AllocBitMap(renderer, texture->w, texture->h, bpp, format, reason);

    if (!texturedata->bitmap) {
        SDL_free(texturedata);
        return SDL_SetError("Failed to allocate bitmap");
    }

    // Check texture parameters just for debug
    // OS4_IsColorModEnabled(texture);
    OS4_IsBlendModeSupported(texture->blendMode);

    texture->internal = texturedata;

    return true;
}

static bool
OS4_ModulateRGB(SDL_Texture *texture, Uint8 *src, int pitch)
{
    OS4_TextureData *texturedata = (OS4_TextureData *)texture->internal;

    if (!texturedata->finalbitmap) {
        dprintf("finalbitmap missing\n");
        return false;
    }

    APTR baseaddress;
    uint32 bytesperrow;

    APTR lock = IGraphics->LockBitMapTags(
        texturedata->finalbitmap,
        LBM_BaseAddress, &baseaddress,
        LBM_BytesPerRow, &bytesperrow,
        TAG_DONE);

    if (!lock) {
        dprintf("Lock failed\n");
        return false;
    }

    const float cr = SDL_clamp(texture->color.r, 0.0f, 1.0f);
    const float cg = SDL_clamp(texture->color.g, 0.0f, 1.0f);
    const float cb = SDL_clamp(texture->color.b, 0.0f, 1.0f);

    for (int y = 0; y < texture->h; y++) {
        Uint32 *readaddress = (Uint32 *)(src + y * pitch);
        Uint32 *writeaddress = (Uint32 *)(baseaddress + y * bytesperrow);

        for (int x = 0; x < texture->w; x++) {
            const Uint32 oldcolor = readaddress[x];
            Uint32 newcolor = (oldcolor & 0xFF000000);

            const Uint8 r = (oldcolor & 0x00FF0000) >> 16;
            const Uint8 g = (oldcolor & 0x0000FF00) >> 8;
            const Uint8 b = (oldcolor & 0x000000FF);

            newcolor |= (int)(r * cr) << 16;
            newcolor |= (int)(g * cg) << 8;
            newcolor |= (int)(b * cb);

            writeaddress[x] = newcolor;
        }
    }

    IGraphics->UnlockBitMap(lock);

    return true;
}

static bool
OS4_NeedRemodulation(SDL_Texture *texture)
{
    OS4_TextureData *texturedata = (OS4_TextureData *)texture->internal;

    return (texture->color.r != texturedata->r ||
            texture->color.g != texturedata->g ||
            texture->color.b != texturedata->b ||
            texturedata->finalbitmap == NULL);
}

bool OS4_SetTextureColorMod(SDL_Renderer *renderer, SDL_Texture *texture)
{
    // Modulate only when needed, it's CPU heavy
    if (OS4_IsColorModEnabled(texture) && OS4_NeedRemodulation(texture)) {
        OS4_RenderData *data = (OS4_RenderData *)renderer->internal;
        OS4_TextureData *texturedata = (OS4_TextureData *)texture->internal;

        if (!texturedata->rambuf) {
            texturedata->rambuf = SDL_malloc(texture->w * texture->h * sizeof(Uint32));
            if (!texturedata->rambuf) {
                return false;
            }

            // Copy texture from VRAM to RAM buffer for faster color modulation.
            // We also temporarily borrow rastport from renderer
            struct BitMap *oldRastPortBM = data->rastport.BitMap;

            data->rastport.BitMap = texturedata->bitmap;

            IGraphics->ReadPixelArray(
                &data->rastport,
                0,
                0,
                texturedata->rambuf,
                0,
                0,
                texture->w * sizeof(Uint32),
                PIXF_A8R8G8B8,
                texture->w,
                texture->h);

            data->rastport.BitMap = oldRastPortBM;
        }

        if (!texturedata->finalbitmap) {
            texturedata->finalbitmap = OS4_AllocBitMap(renderer, texture->w, texture->h, 32, PIXF_A8R8G8B8, "color modulation");
            if (!texturedata->finalbitmap) {
                return SDL_OutOfMemory();
            }
        }

        if (!OS4_ModulateRGB(texture, texturedata->rambuf, texture->w * sizeof(Uint32))) {
            return SDL_SetError("RGB modulation failed");
        }

        // Remember last values so that we can avoid re-modulation with same parameters
        texturedata->r = texture->color.r;
        texturedata->g = texture->color.g;
        texturedata->b = texture->color.b;

        // Workaround: color modulation cannot be batched due to texture manipulation
        SDL_FlushRenderer(renderer);
    }

    return true;
}

static void OS4_InvalidateColorModState(OS4_TextureData *texturedata)
{
    SDL_free(texturedata->rambuf);

    texturedata->rambuf = NULL;

    texturedata->r = -1.0f;
    texturedata->g = -1.0f;
    texturedata->b = -1.0f;
}

bool OS4_UpdateTexture(SDL_Renderer *renderer, SDL_Texture *texture,
                       const SDL_Rect *rect, const void *pixels, int pitch)
{
    OS4_TextureData *texturedata = (OS4_TextureData *)texture->internal;

#ifdef SDL_HAVE_YUV
    if (texture->format == SDL_PIXELFORMAT_IYUV || texture->format == SDL_PIXELFORMAT_YV12) {
        const Uint8 *yPlane = pixels;
        const Uint8 *secondPlane = yPlane + rect->h * pitch;
        const Uint8 *thirdPlane = secondPlane + ((rect->h + 1) / 2) * ((pitch + 1) / 2);
        const Uint8 *uPlane;
        const Uint8 *vPlane;
        const int yPitch = pitch;
        const int uvPitch = (pitch + 1) / 2;

        if (texture->format == SDL_PIXELFORMAT_IYUV) {
            uPlane = secondPlane;
            vPlane = thirdPlane;
        } else {
            uPlane = thirdPlane;
            vPlane = secondPlane;
        }

        return OS4_UpdateTextureYUV(renderer, texture, rect,
                                    yPlane, yPitch,
                                    uPlane, uvPitch,
                                    vPlane, uvPitch);
    }
#endif

    const int32 ret = IGraphics->BltBitMapTags(
        BLITA_Source, pixels,
        BLITA_SrcType, BLITT_ARGB32,
        BLITA_SrcBytesPerRow, pitch,
        BLITA_Dest, texturedata->bitmap,
        BLITA_DestX, rect->x,
        BLITA_DestY, rect->y,
        BLITA_Width, rect->w,
        BLITA_Height, rect->h,
        TAG_DONE);

    if (ret != -1) {
        return SDL_SetError("BltBitMapTags(): %ld", ret);
    }

    OS4_InvalidateColorModState(texturedata);

    return true;
}

#ifdef SDL_HAVE_YUV
struct YUVInfo
{
    Uint8 *yPtr;
    Uint8 *uPtr;
    Uint8 *vPtr;
    int yPitch;
    int uPitch;
    int vPitch;
};

bool OS4_UpdateTextureYUV(SDL_Renderer *renderer, SDL_Texture *texture,
                          const SDL_Rect *rect,
                          const Uint8 *Yplane, int Ypitch,
                          const Uint8 *Uplane, int Upitch,
                          const Uint8 *Vplane, int Vpitch)
{
    OS4_TextureData *texturedata = (OS4_TextureData *)texture->internal;

    if (texture->format != SDL_PIXELFORMAT_IYUV && texture->format != SDL_PIXELFORMAT_YV12) {
        return SDL_SetError("Unsupported texture format %d", texture->format);
    }

    struct PlanarYUVInfo info;

    texturedata->lock = IGraphics->LockBitMapTags(
        texturedata->bitmap,
        LBM_PlanarYUVInfo, &info,
        TAG_DONE);

    if (!texturedata->lock) {
        return SDL_SetError("Lock failed");
    }

    struct YUVInfo src;
    struct YUVInfo dst;

    src.yPtr = (Uint8 *)Yplane;
    src.uPtr = (Uint8 *)Uplane;
    src.vPtr = (Uint8 *)Vplane;
    src.yPitch = Ypitch;
    src.uPitch = Upitch;
    src.vPitch = Vpitch;

    dst.yPtr = info.YMemory;
    dst.uPtr = info.UMemory;
    dst.vPtr = info.VMemory;
    dst.yPitch = info.YBytesPerRow;
    dst.uPitch = info.UBytesPerRow;
    dst.vPitch = info.VBytesPerRow;

    // dprintf("YMemory %p, UMemory %p, VMemory %p, YBytesPerRow %u, UBytesPerRow %u, VBytesPerRow %u\n",
    //         dst.yPtr, dst.uPtr, dst.vPtr, dst.yPitch, dst.uPitch, dst.vPitch);

    dst.yPtr += rect->x + rect->y * dst.yPitch;

    for (int row = 0; row < rect->h; row++) {
        IExec->CopyMem(src.yPtr, dst.yPtr, rect->w);

        src.yPtr += src.yPitch;
        dst.yPtr += dst.yPitch;
    }

    dst.uPtr += rect->x / 2 + rect->y / 2 * dst.uPitch;
    dst.vPtr += rect->x / 2 + rect->y / 2 * dst.vPitch;

    const ULONG bytesToCopy = (rect->w + 1) / 2;

    for (int row = 0; row < (rect->h + 1) / 2; row++) {
        IExec->CopyMem(src.uPtr, dst.uPtr, bytesToCopy);
        IExec->CopyMem(src.vPtr, dst.vPtr, bytesToCopy);

        src.uPtr += src.uPitch;
        src.vPtr += src.vPitch;

        dst.uPtr += dst.uPitch;
        dst.vPtr += dst.vPitch;
    }

    IGraphics->UnlockBitMap(texturedata->lock);

    OS4_InvalidateColorModState(texturedata);

    return true;
}
#endif

bool OS4_LockTexture(SDL_Renderer *renderer, SDL_Texture *texture,
                     const SDL_Rect *rect, void **pixels, int *pitch)
{
    OS4_TextureData *texturedata = (OS4_TextureData *)texture->internal;

    APTR baseaddress;
    uint32 bytesperrow;

    // dprintf("Called\n");

    if (texture->format != SDL_PIXELFORMAT_ARGB8888) {
        // TODO: support YUV
        dprintf("Unsupported pixel format %d\n", texture->format);
        return SDL_SetError("Unsupported pixel format");
    }

    texturedata->lock = IGraphics->LockBitMapTags(
        texturedata->bitmap,
        LBM_BaseAddress, &baseaddress,
        LBM_BytesPerRow, &bytesperrow,
        TAG_DONE);

    if (!texturedata->lock) {
        return SDL_SetError("Lock failed");
    }

    *pixels = (void *)((Uint8 *)baseaddress + rect->y * bytesperrow + rect->x * 4);
    *pitch = bytesperrow;

    return true;
}

void OS4_UnlockTexture(SDL_Renderer *renderer, SDL_Texture *texture)
{
    OS4_TextureData *texturedata = (OS4_TextureData *)texture->internal;

    // dprintf("Called\n");

    if (texturedata->lock) {
        IGraphics->UnlockBitMap(texturedata->lock);
        texturedata->lock = NULL;
    }

    OS4_InvalidateColorModState(texturedata);
}

bool OS4_SetRenderTarget(SDL_Renderer *renderer, SDL_Texture *texture)
{
    OS4_RenderData *data = (OS4_RenderData *)renderer->internal;

    if (texture) {
        OS4_TextureData *texturedata = (OS4_TextureData *)texture->internal;
        data->target = texturedata->bitmap;

        // dprintf("Render target texture %p (bitmap %p)\n", texture, data->target);
    } else {
        data->target = data->bitmap;
        // dprintf("Render target window\n");
    }
    return true;
}

void OS4_DestroyTexture(SDL_Renderer *renderer, SDL_Texture *texture)
{
    OS4_TextureData *texturedata = (OS4_TextureData *)texture->internal;

    if (!texturedata) {
        return;
    }

    if (texturedata->bitmap) {
        // dprintf("Freeing texture bitmap %p\n", texturedata->bitmap);
        IGraphics->FreeBitMap(texturedata->bitmap);
        texturedata->bitmap = NULL;
    }

    if (texturedata->finalbitmap) {
        IGraphics->FreeBitMap(texturedata->finalbitmap);
        texturedata->finalbitmap = NULL;
    }

    if (texturedata->rambuf) {
        SDL_free(texturedata->rambuf);
        texturedata->rambuf = NULL;
    }

    SDL_free(texturedata);
}

#endif // !SDL_RENDER_DISABLED
