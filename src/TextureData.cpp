#include "TextureData.h"
#include "session/Item.h"
#include <QImageReader>
#include <QFileInfo>
#include <QtEndian>
#include <cstring>
#include <limits>

#if defined(OPENIMAGEIO_ENABLED)
#  if defined(_MSC_VER)
#    pragma warning(disable : 4267)
#  endif
#  include <OpenImageIO/imageio.h>
#endif

#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb/stb_image_resize2.h"

using TF = Texture::Format;
using TT = Texture::Target;

namespace {
    enum PixelFormat : uint32_t {
        NoSourceFormat = 0, // GL_NONE
        Red = 0x1903, // GL_RED
        RG = 0x8227, // GL_RG
        RGB = 0x1907, // GL_RGB
        BGR = 0x80E0, // GL_BGR
        RGBA = 0x1908, // GL_RGBA
        BGRA = 0x80E1, // GL_BGRA
        Red_Integer = 0x8D94, // GL_RED_INTEGER
        RG_Integer = 0x8228, // GL_RG_INTEGER
        RGB_Integer = 0x8D98, // GL_RGB_INTEGER
        BGR_Integer = 0x8D9A, // GL_BGR_INTEGER
        RGBA_Integer = 0x8D99, // GL_RGBA_INTEGER
        BGRA_Integer = 0x8D9B, // GL_BGRA_INTEGER
        Stencil = 0x1901, // GL_STENCIL_INDEX
        Depth = 0x1902, // GL_DEPTH_COMPONENT
        DepthStencil = 0x84F9, // GL_DEPTH_STENCIL
        Alpha = 0x1906, // GL_ALPHA
        Luminance = 0x1909, // GL_LUMINANCE
        LuminanceAlpha = 0x190A // GL_LUMINANCE_ALPHA
    };

    enum PixelType : uint32_t {
        NoPixelType = 0, // GL_NONE
        Int8 = 0x1400, // GL_BYTE
        UInt8 = 0x1401, // GL_UNSIGNED_BYTE
        Int16 = 0x1402, // GL_SHORT
        UInt16 = 0x1403, // GL_UNSIGNED_SHORT
        Int32 = 0x1404, // GL_INT
        UInt32 = 0x1405, // GL_UNSIGNED_INT
        Float16 = 0x140B, // GL_HALF_FLOAT
        Float16OES = 0x8D61, // GL_HALF_FLOAT_OES
        Float32 = 0x1406, // GL_FLOAT
        UInt32_RGB9_E5 = 0x8C3E, // GL_UNSIGNED_INT_5_9_9_9_REV
        UInt32_RG11B10F = 0x8C3B, // GL_UNSIGNED_INT_10F_11F_11F_REV
        UInt8_RG3B2 = 0x8032, // GL_UNSIGNED_BYTE_3_3_2
        UInt8_RG3B2_Rev = 0x8362, // GL_UNSIGNED_BYTE_2_3_3_REV
        UInt16_RGB5A1 = 0x8034, // GL_UNSIGNED_SHORT_5_5_5_1
        UInt16_RGB5A1_Rev = 0x8366, // GL_UNSIGNED_SHORT_1_5_5_5_REV
        UInt16_R5G6B5 = 0x8363, // GL_UNSIGNED_SHORT_5_6_5
        UInt16_R5G6B5_Rev = 0x8364, // GL_UNSIGNED_SHORT_5_6_5_REV
        UInt16_RGBA4 = 0x8033, // GL_UNSIGNED_SHORT_4_4_4_4
        UInt16_RGBA4_Rev = 0x8365, // GL_UNSIGNED_SHORT_4_4_4_4_REV
        UInt32_RGBA8 = 0x8035, // GL_UNSIGNED_INT_8_8_8_8
        UInt32_RGBA8_Rev = 0x8367, // GL_UNSIGNED_INT_8_8_8_8_REV
        UInt32_RGB10A2 = 0x8036, // GL_UNSIGNED_INT_10_10_10_2
        UInt32_RGB10A2_Rev = 0x8368, // GL_UNSIGNED_INT_2_10_10_10_REV
        UInt32_D24S8 = 0x84FA, // GL_UNSIGNED_INT_24_8
        Float32_D32_UInt32_S8_X24 = 0x8DAD // GL_FLOAT_32_UNSIGNED_INT_24_8_REV
    };

    enum class VulkanFormat : uint32_t {
        UNDEFINED = 0,
        R4G4B4A4_UNORM_PACK16 = 2,
        R5G6B5_UNORM_PACK16 = 4,
        A1R5G5B5_UNORM_PACK16 = 8,
        R8_UNORM = 9,
        R8_SNORM = 10,
        R8_UINT = 13,
        R8_SINT = 14,
        R8G8_UNORM = 16,
        R8G8_SNORM = 17,
        R8G8_UINT = 20,
        R8G8_SINT = 21,
        R8G8B8_UNORM = 23,
        R8G8B8_SNORM = 24,
        R8G8B8_UINT = 27,
        R8G8B8_SINT = 28,
        R8G8B8_SRGB = 29,
        R8G8B8A8_UNORM = 37,
        R8G8B8A8_SNORM = 38,
        R8G8B8A8_UINT = 41,
        R8G8B8A8_SINT = 42,
        R8G8B8A8_SRGB = 43,
        A2R10G10B10_UNORM_PACK32 = 58,
        A2B10G10R10_UNORM_PACK32 = 64,
        R16_UNORM = 70,
        R16_SNORM = 71,
        R16_UINT = 74,
        R16_SINT = 75,
        R16_SFLOAT = 76,
        R16G16_UNORM = 77,
        R16G16_SNORM = 78,
        R16G16_UINT = 81,
        R16G16_SINT = 82,
        R16G16_SFLOAT = 83,
        R16G16B16_UNORM = 84,
        R16G16B16_SNORM = 85,
        R16G16B16_UINT = 88,
        R16G16B16_SINT = 89,
        R16G16B16_SFLOAT = 90,
        R16G16B16A16_UNORM = 91,
        R16G16B16A16_SNORM = 92,
        R16G16B16A16_UINT = 95,
        R16G16B16A16_SINT = 96,
        R16G16B16A16_SFLOAT = 97,
        R32_UINT = 98,
        R32_SINT = 99,
        R32_SFLOAT = 100,
        R32G32_UINT = 101,
        R32G32_SINT = 102,
        R32G32_SFLOAT = 103,
        R32G32B32_UINT = 104,
        R32G32B32_SINT = 105,
        R32G32B32_SFLOAT = 106,
        R32G32B32A32_UINT = 107,
        R32G32B32A32_SINT = 108,
        R32G32B32A32_SFLOAT = 109,
        B10G11R11_UFLOAT_PACK32 = 122,
        E5B9G9R9_UFLOAT_PACK32 = 123,
        D16_UNORM = 124,
        X8_D24_UNORM_PACK32 = 125,
        D32_SFLOAT = 126,
        S8_UINT = 127,
        D24_UNORM_S8_UINT = 129,
        D32_SFLOAT_S8_UINT = 130,
        BC1_RGB_UNORM_BLOCK = 131,
        BC1_RGB_SRGB_BLOCK = 132,
        BC1_RGBA_UNORM_BLOCK = 133,
        BC1_RGBA_SRGB_BLOCK = 134,
        BC2_UNORM_BLOCK = 135,
        BC2_SRGB_BLOCK = 136,
        BC3_UNORM_BLOCK = 137,
        BC3_SRGB_BLOCK = 138,
        BC4_UNORM_BLOCK = 139,
        BC4_SNORM_BLOCK = 140,
        BC5_UNORM_BLOCK = 141,
        BC5_SNORM_BLOCK = 142,
        BC6H_UFLOAT_BLOCK = 143,
        BC6H_SFLOAT_BLOCK = 144,
        BC7_UNORM_BLOCK = 145,
        BC7_SRGB_BLOCK = 146,
        ETC2_R8G8B8_UNORM_BLOCK = 147,
        ETC2_R8G8B8_SRGB_BLOCK = 148,
        ETC2_R8G8B8A1_UNORM_BLOCK = 149,
        ETC2_R8G8B8A1_SRGB_BLOCK = 150,
        ETC2_R8G8B8A8_UNORM_BLOCK = 151,
        ETC2_R8G8B8A8_SRGB_BLOCK = 152,
        EAC_R11_UNORM_BLOCK = 153,
        EAC_R11_SNORM_BLOCK = 154,
        EAC_R11G11_UNORM_BLOCK = 155,
        EAC_R11G11_SNORM_BLOCK = 156,
        ASTC_4x4_UNORM_BLOCK = 157,
        ASTC_4x4_SRGB_BLOCK = 158,
        ASTC_5x4_UNORM_BLOCK = 159,
        ASTC_5x4_SRGB_BLOCK = 160,
        ASTC_5x5_UNORM_BLOCK = 161,
        ASTC_5x5_SRGB_BLOCK = 162,
        ASTC_6x5_UNORM_BLOCK = 163,
        ASTC_6x5_SRGB_BLOCK = 164,
        ASTC_6x6_UNORM_BLOCK = 165,
        ASTC_6x6_SRGB_BLOCK = 166,
        ASTC_8x5_UNORM_BLOCK = 167,
        ASTC_8x5_SRGB_BLOCK = 168,
        ASTC_8x6_UNORM_BLOCK = 169,
        ASTC_8x6_SRGB_BLOCK = 170,
        ASTC_8x8_UNORM_BLOCK = 171,
        ASTC_8x8_SRGB_BLOCK = 172,
        ASTC_10x5_UNORM_BLOCK = 173,
        ASTC_10x5_SRGB_BLOCK = 174,
        ASTC_10x6_UNORM_BLOCK = 175,
        ASTC_10x6_SRGB_BLOCK = 176,
        ASTC_10x8_UNORM_BLOCK = 177,
        ASTC_10x8_SRGB_BLOCK = 178,
        ASTC_10x10_UNORM_BLOCK = 179,
        ASTC_10x10_SRGB_BLOCK = 180,
        ASTC_12x10_UNORM_BLOCK = 181,
        ASTC_12x10_SRGB_BLOCK = 182,
        ASTC_12x12_UNORM_BLOCK = 183,
        ASTC_12x12_SRGB_BLOCK = 184,
    };

    Texture::Format getTextureFormatFromVkFormat(VulkanFormat format)
    {
        using VF = VulkanFormat;
        switch (format) {
        case VF::R8_UNORM:           return TF::R8_UNorm;
        case VF::R8G8_UNORM:         return TF::RG8_UNorm;
        case VF::R8G8B8_UNORM:       return TF::RGB8_UNorm;
        case VF::R8G8B8A8_UNORM:     return TF::RGBA8_UNorm;
        case VF::R16_UNORM:          return TF::R16_UNorm;
        case VF::R16G16_UNORM:       return TF::RG16_UNorm;
        case VF::R16G16B16_UNORM:    return TF::RGB16_UNorm;
        case VF::R16G16B16A16_UNORM: return TF::RGBA16_UNorm;

        case VF::R8_SNORM:           return TF::R8_SNorm;
        case VF::R8G8_SNORM:         return TF::RG8_SNorm;
        case VF::R8G8B8_SNORM:       return TF::RGB8_SNorm;
        case VF::R8G8B8A8_SNORM:     return TF::RGBA8_SNorm;
        case VF::R16_SNORM:          return TF::R16_SNorm;
        case VF::R16G16_SNORM:       return TF::RG16_SNorm;
        case VF::R16G16B16_SNORM:    return TF::RGB16_SNorm;
        case VF::R16G16B16A16_SNORM: return TF::RGBA16_SNorm;

        case VF::R8_UINT:           return TF::R8U;
        case VF::R8G8_UINT:         return TF::RG8U;
        case VF::R8G8B8_UINT:       return TF::RGB8U;
        case VF::R8G8B8A8_UINT:     return TF::RGBA8U;
        case VF::R16_UINT:          return TF::R16U;
        case VF::R16G16_UINT:       return TF::RG16U;
        case VF::R16G16B16_UINT:    return TF::RGB16U;
        case VF::R16G16B16A16_UINT: return TF::RGBA16U;
        case VF::R32_UINT:          return TF::R32U;
        case VF::R32G32_UINT:       return TF::RG32U;
        case VF::R32G32B32_UINT:    return TF::RGB32U;
        case VF::R32G32B32A32_UINT: return TF::RGBA32U;

        case VF::R8_SINT:           return TF::R8I;
        case VF::R8G8_SINT:         return TF::RG8I;
        case VF::R8G8B8_SINT:       return TF::RGB8I;
        case VF::R8G8B8A8_SINT:     return TF::RGBA8I;
        case VF::R16_SINT:          return TF::R16I;
        case VF::R16G16_SINT:       return TF::RG16I;
        case VF::R16G16B16_SINT:    return TF::RGB16I;
        case VF::R16G16B16A16_SINT: return TF::RGBA16I;
        case VF::R32_SINT:          return TF::R32I;
        case VF::R32G32_SINT:       return TF::RG32I;
        case VF::R32G32B32_SINT:    return TF::RGB32I;
        case VF::R32G32B32A32_SINT: return TF::RGBA32I;

        case VF::R16_SFLOAT:          return TF::R16F;
        case VF::R16G16_SFLOAT:       return TF::RG16F;
        case VF::R16G16B16_SFLOAT:    return TF::RGB16F;
        case VF::R16G16B16A16_SFLOAT: return TF::RGBA16F;
        case VF::R32_SFLOAT:          return TF::R32F;
        case VF::R32G32_SFLOAT:       return TF::RG32F;
        case VF::R32G32B32_SFLOAT:    return TF::RGB32F;
        case VF::R32G32B32A32_SFLOAT: return TF::RGBA32F;

        case VF::E5B9G9R9_UFLOAT_PACK32:   return TF::RGB9E5;
        case VF::B10G11R11_UFLOAT_PACK32:  return TF::RG11B10F;
        case VF::R5G6B5_UNORM_PACK16:      return TF::R5G6B5;
        case VF::A1R5G5B5_UNORM_PACK16:    return TF::RGB5A1;
        case VF::R4G4B4A4_UNORM_PACK16:    return TF::RGBA4;
        case VF::A2R10G10B10_UNORM_PACK32:
        case VF::A2B10G10R10_UNORM_PACK32: return TF::RGB10A2;

        case VF::D16_UNORM:           return TF::D16;
        case VF::X8_D24_UNORM_PACK32: return TF::D24;
        case VF::D32_SFLOAT:          return TF::D32F;
        case VF::S8_UINT:             return TF::S8;
        case VF::D24_UNORM_S8_UINT:   return TF::D24S8;
        case VF::D32_SFLOAT_S8_UINT:  return TF::D32FS8X24;

        case VF::BC1_RGB_UNORM_BLOCK:  return TF::RGB_DXT1;
        case VF::BC1_RGB_SRGB_BLOCK:   return TF::SRGB_DXT1;
        case VF::BC1_RGBA_UNORM_BLOCK: return TF::RGBA_DXT1;
        case VF::BC1_RGBA_SRGB_BLOCK:  return TF::SRGB_Alpha_DXT1;
        case VF::BC2_UNORM_BLOCK:      return TF::RGBA_DXT3;
        case VF::BC2_SRGB_BLOCK:       return TF::SRGB_Alpha_DXT3;
        case VF::BC3_UNORM_BLOCK:      return TF::RGBA_DXT5;
        case VF::BC3_SRGB_BLOCK:       return TF::SRGB_Alpha_DXT5;
        case VF::BC4_UNORM_BLOCK:      return TF::R_ATI1N_UNorm;
        case VF::BC4_SNORM_BLOCK:      return TF::R_ATI1N_SNorm;
        case VF::BC5_UNORM_BLOCK:      return TF::RG_ATI2N_UNorm;
        case VF::BC5_SNORM_BLOCK:      return TF::RG_ATI2N_SNorm;
        case VF::BC6H_UFLOAT_BLOCK:    return TF::RGB_BP_UNSIGNED_FLOAT;
        case VF::BC6H_SFLOAT_BLOCK:    return TF::RGB_BP_SIGNED_FLOAT;
        case VF::BC7_UNORM_BLOCK:      return TF::RGB_BP_UNorm;
        case VF::BC7_SRGB_BLOCK:       return TF::SRGB_BP_UNorm;

        case VF::ETC2_R8G8B8_UNORM_BLOCK: return TF::RGB8_ETC2;
        case VF::ETC2_R8G8B8_SRGB_BLOCK:  return TF::SRGB8_ETC2;
        case VF::ETC2_R8G8B8A1_UNORM_BLOCK:
            return TF::RGB8_PunchThrough_Alpha1_ETC2;
        case VF::ETC2_R8G8B8A1_SRGB_BLOCK:
            return TF::SRGB8_PunchThrough_Alpha1_ETC2;
        case VF::ETC2_R8G8B8A8_UNORM_BLOCK: return TF::RGBA8_ETC2_EAC;
        case VF::ETC2_R8G8B8A8_SRGB_BLOCK:  return TF::SRGB8_Alpha8_ETC2_EAC;
        case VF::EAC_R11_UNORM_BLOCK:       return TF::R11_EAC_UNorm;
        case VF::EAC_R11_SNORM_BLOCK:       return TF::R11_EAC_SNorm;
        case VF::EAC_R11G11_UNORM_BLOCK:    return TF::RG11_EAC_UNorm;
        case VF::EAC_R11G11_SNORM_BLOCK:    return TF::RG11_EAC_SNorm;

        case VF::ASTC_4x4_UNORM_BLOCK:   return TF::RGBA_ASTC_4x4;
        case VF::ASTC_5x4_UNORM_BLOCK:   return TF::RGBA_ASTC_5x4;
        case VF::ASTC_5x5_UNORM_BLOCK:   return TF::RGBA_ASTC_5x5;
        case VF::ASTC_6x5_UNORM_BLOCK:   return TF::RGBA_ASTC_6x5;
        case VF::ASTC_6x6_UNORM_BLOCK:   return TF::RGBA_ASTC_6x6;
        case VF::ASTC_8x5_UNORM_BLOCK:   return TF::RGBA_ASTC_8x5;
        case VF::ASTC_8x6_UNORM_BLOCK:   return TF::RGBA_ASTC_8x6;
        case VF::ASTC_8x8_UNORM_BLOCK:   return TF::RGBA_ASTC_8x8;
        case VF::ASTC_10x5_UNORM_BLOCK:  return TF::RGBA_ASTC_10x5;
        case VF::ASTC_10x6_UNORM_BLOCK:  return TF::RGBA_ASTC_10x6;
        case VF::ASTC_10x8_UNORM_BLOCK:  return TF::RGBA_ASTC_10x8;
        case VF::ASTC_10x10_UNORM_BLOCK: return TF::RGBA_ASTC_10x10;
        case VF::ASTC_12x10_UNORM_BLOCK: return TF::RGBA_ASTC_12x10;
        case VF::ASTC_12x12_UNORM_BLOCK: return TF::RGBA_ASTC_12x12;
        case VF::ASTC_4x4_SRGB_BLOCK:    return TF::SRGB8_Alpha8_ASTC_4x4;
        case VF::ASTC_5x4_SRGB_BLOCK:    return TF::SRGB8_Alpha8_ASTC_5x4;
        case VF::ASTC_5x5_SRGB_BLOCK:    return TF::SRGB8_Alpha8_ASTC_5x5;
        case VF::ASTC_6x5_SRGB_BLOCK:    return TF::SRGB8_Alpha8_ASTC_6x5;
        case VF::ASTC_6x6_SRGB_BLOCK:    return TF::SRGB8_Alpha8_ASTC_6x6;
        case VF::ASTC_8x5_SRGB_BLOCK:    return TF::SRGB8_Alpha8_ASTC_8x5;
        case VF::ASTC_8x6_SRGB_BLOCK:    return TF::SRGB8_Alpha8_ASTC_8x6;
        case VF::ASTC_8x8_SRGB_BLOCK:    return TF::SRGB8_Alpha8_ASTC_8x8;
        case VF::ASTC_10x5_SRGB_BLOCK:   return TF::SRGB8_Alpha8_ASTC_10x5;
        case VF::ASTC_10x6_SRGB_BLOCK:   return TF::SRGB8_Alpha8_ASTC_10x6;
        case VF::ASTC_10x8_SRGB_BLOCK:   return TF::SRGB8_Alpha8_ASTC_10x8;
        case VF::ASTC_10x10_SRGB_BLOCK:  return TF::SRGB8_Alpha8_ASTC_10x10;
        case VF::ASTC_12x10_SRGB_BLOCK:  return TF::SRGB8_Alpha8_ASTC_12x10;
        case VF::ASTC_12x12_SRGB_BLOCK:  return TF::SRGB8_Alpha8_ASTC_12x12;

        case VF::R8G8B8_SRGB:   return TF::SRGB8;
        case VF::R8G8B8A8_SRGB: return TF::SRGB8_Alpha8;
        default:                return TF::NoFormat;
        }
    }

    const ktxTexture1 *asTexture1(const ktxTexture *texture)
    {
        return reinterpret_cast<const ktxTexture1 *>(texture);
    }

    ktxTexture1 *asTexture1(ktxTexture *texture)
    {
        return reinterpret_cast<ktxTexture1 *>(texture);
    }

    const ktxTexture2 *asTexture2(const ktxTexture *texture)
    {
        return reinterpret_cast<const ktxTexture2 *>(texture);
    }

    ktxTexture2 *asTexture2(ktxTexture *texture)
    {
        return reinterpret_cast<ktxTexture2 *>(texture);
    }

    Texture::Format getTextureFormat(const ktxTexture &texture)
    {
        if (texture.classId == ktxTexture1_c)
            return static_cast<TF>(asTexture1(&texture)->glInternalformat);
        if (texture.classId == ktxTexture2_c)
            return getTextureFormatFromVkFormat(
                static_cast<VulkanFormat>(asTexture2(&texture)->vkFormat));
        return TF::NoFormat;
    }

    // TODO: remove when libKTX is fixed
    void fixFormat(ktxTexture1 &texture)
    {
#if defined(OPENGL_ENABLED)
        auto glGetFormatFromInternalFormat = [](const GLenum internalFormat) {
            switch (internalFormat) {
            case GL_R8UI:
                return GL_RED_INTEGER; // 1-component, 8-bit unsigned integer
            case GL_RG8UI:
                return GL_RG_INTEGER; // 2-component, 8-bit unsigned integer
            case GL_RGB8UI:
                return GL_RGB_INTEGER; // 3-component, 8-bit unsigned integer
            case GL_RGBA8UI:
                return GL_RGBA_INTEGER; // 4-component, 8-bit unsigned integer

            case GL_R8I:
                return GL_RED_INTEGER; // 1-component, 8-bit signed integer
            case GL_RG8I:
                return GL_RG_INTEGER; // 2-component, 8-bit signed integer
            case GL_RGB8I:
                return GL_RGB_INTEGER; // 3-component, 8-bit signed integer
            case GL_RGBA8I:
                return GL_RGBA_INTEGER; // 4-component, 8-bit signed integer

            case GL_R16UI:
                return GL_RED_INTEGER; // 1-component, 16-bit unsigned integer
            case GL_RG16UI:
                return GL_RG_INTEGER; // 2-component, 16-bit unsigned integer
            case GL_RGB16UI:
                return GL_RGB_INTEGER; // 3-component, 16-bit unsigned integer
            case GL_RGBA16UI:
                return GL_RGBA_INTEGER; // 4-component, 16-bit unsigned integer

            case GL_R16I:
                return GL_RED_INTEGER; // 1-component, 16-bit signed integer
            case GL_RG16I:
                return GL_RG_INTEGER; // 2-component, 16-bit signed integer
            case GL_RGB16I:
                return GL_RGB_INTEGER; // 3-component, 16-bit signed integer
            case GL_RGBA16I:
                return GL_RGBA_INTEGER; // 4-component, 16-bit signed integer

            case GL_R32UI:
                return GL_RED_INTEGER; // 1-component, 32-bit unsigned integer
            case GL_RG32UI:
                return GL_RG_INTEGER; // 2-component, 32-bit unsigned integer
            case GL_RGB32UI:
                return GL_RGB_INTEGER; // 3-component, 32-bit unsigned integer
            case GL_RGBA32UI:
                return GL_RGBA_INTEGER; // 4-component, 32-bit unsigned integer

            case GL_R32I:
                return GL_RED_INTEGER; // 1-component, 32-bit signed integer
            case GL_RG32I:
                return GL_RG_INTEGER; // 2-component, 32-bit signed integer
            case GL_RGB32I:
                return GL_RGB_INTEGER; // 3-component, 32-bit signed integer
            case GL_RGBA32I:
                return GL_RGBA_INTEGER; // 4-component, 32-bit signed integer

            case GL_RGB10_A2UI:
                return GL_RGBA_INTEGER; // 4-component 10:10:10:2,  unsigned
            default: return GL_NONE;
            }
        };
        if (auto format =
                glGetFormatFromInternalFormat(texture.glInternalformat))
            texture.glFormat = format;
#endif // defined(OPENGL_ENABLED)
    }

    QImage::Format getNextNativeImageFormat(QImage::Format format)
    {
        switch (format) {
        case QImage::Format_Mono:
        case QImage::Format_MonoLSB:
        case QImage::Format_Alpha8:
        case QImage::Format_Grayscale8:            return QImage::Format_Grayscale8;
        case QImage::Format_BGR30:
        case QImage::Format_A2BGR30_Premultiplied:
        case QImage::Format_RGB30:
        case QImage::Format_A2RGB30_Premultiplied:
        case QImage::Format_RGBX64:
        case QImage::Format_RGBA64:
        case QImage::Format_RGBA64_Premultiplied:  return QImage::Format_RGBA64;
        case QImage::Format_Grayscale16:           return QImage::Format_Grayscale16;
#if (QT_VERSION >= QT_VERSION_CHECK(6, 2, 0))
        case QImage::Format_RGBX16FPx4:
        case QImage::Format_RGBA16FPx4:
        case QImage::Format_RGBA16FPx4_Premultiplied:
            return QImage::Format_RGBA16FPx4;
        case QImage::Format_RGBX32FPx4:
        case QImage::Format_RGBA32FPx4:
        case QImage::Format_RGBA32FPx4_Premultiplied:
            return QImage::Format_RGBA32FPx4;
#endif
        default: return QImage::Format_RGBA8888;
        }
    }

    Texture::Format getTextureFormat(QImage::Format format)
    {
        switch (format) {
        case QImage::Format_RGB30:       return TF::RGB10A2;
        case QImage::Format_RGB888:      return TF::RGB8_UNorm;
        case QImage::Format_RGBA8888:    return TF::RGBA8_UNorm;
        case QImage::Format_RGBA64:      return TF::RGBA16_UNorm;
        case QImage::Format_Grayscale8:  return TF::R8_UNorm;
        case QImage::Format_Grayscale16: return TF::R16_UNorm;
#if (QT_VERSION >= QT_VERSION_CHECK(6, 2, 0))
        case QImage::Format_RGBA16FPx4: return TF::RGBA16F;
        case QImage::Format_RGBA32FPx4: return TF::RGBA32F;
#endif
        default: return TF::NoFormat;
        }
    }

    QImage::Format getImageFormat(uint32_t format, uint32_t type)
    {
        switch (type) {
        case PixelType::Int8:
        case PixelType::UInt8:
            switch (format) {
            case PixelFormat::Red:
            case PixelFormat::Red_Integer:
            case PixelFormat::Depth:
            case PixelFormat::Stencil:     return QImage::Format_Grayscale8;

            case PixelFormat::RGB:
            case PixelFormat::RGB_Integer: return QImage::Format_RGB888;

            case PixelFormat::RGBA:
            case PixelFormat::RGBA_Integer: return QImage::Format_RGBA8888;

            default: return QImage::Format_Invalid;
            }

        case PixelType::Int16:
        case PixelType::UInt16:
            switch (format) {
            case PixelFormat::RGBA:
            case PixelFormat::RGBA_Integer: return QImage::Format_RGBA64;

            default: return QImage::Format_Invalid;
            }

        case PixelType::UInt32_D24S8: return QImage::Format_RGBA8888;

        default: return QImage::Format_Invalid;
        }
    }

    bool isDepthStencilFormat(Texture::Format format)
    {
        switch (format) {
        case TF::D16:
        case TF::D24:
        case TF::D24S8:
        case TF::D32:
        case TF::D32F:
        case TF::D32FS8X24:
        case TF::S8:        return true;
        default:            return false;
        }
    }

    bool supportsMipGeneration(Texture::Target target, Texture::Format format)
    {
        switch (target) {
        case TT::Target1D:
        case TT::Target1DArray:
        case TT::Target2D:
        case TT::Target2DArray:
        case TT::Target3D:
        case TT::TargetCubeMap:
        case TT::TargetCubeMapArray: break;
        default:                     return false;
        }

        if (isDepthStencilFormat(format))
            return false;

        if (getTextureDataType(format) == TextureDataType::Compressed)
            return false;

        const auto sampleType = getTextureSampleType(format);
        return (sampleType == TextureSampleType::Normalized
            || sampleType == TextureSampleType::Normalized_sRGB
            || sampleType == TextureSampleType::Float);
    }

    template <typename Dest, typename T>
    Dest saturate(T value)
    {
        const auto min = std::numeric_limits<Dest>::lowest();
        const auto max = std::numeric_limits<Dest>::max();
        if constexpr (std::integral<Dest> && std::integral<T>) {
            return static_cast<Dest>(std::cmp_less(value, min) ?
                min : std::cmp_less(max, value) ?
                max : value);
        }
        else {
            const auto v = static_cast<long double>(value);
            return static_cast<Dest>(v < min ? min : max < v ? max : v);
        }
    }

    template <typename Source, typename Dest, int Shift>
    void convert(const Source *source, Dest *dest, int pixels,
        int sourceComponents, int destComponents)
    {
        for (auto i = 0; i < pixels; ++i) {
            for (auto c = 0; c < destComponents; ++c) {
                const auto v = (c < sourceComponents ? source[c]
                        : c < 3 ? Source{ }
                                : std::numeric_limits<Source>::max());
                if constexpr (Shift < 0) {
                    if constexpr (std::is_floating_point_v<Dest>
                        || std::is_floating_point_v<Source>) {
                        dest[c] = saturate<Dest>(v / (1ull << -Shift));
                    } else {
                        dest[c] = saturate<Dest>(v >> -Shift);
                    }
                } else {
                    if constexpr (std::is_floating_point_v<Dest>
                        || std::is_floating_point_v<Source>) {
                        dest[c] = saturate<Dest>(v * (1ull << Shift));
                    } else {
                        dest[c] = saturate<Dest>(v << Shift);
                    }
                }
            }
            source += sourceComponents;
            dest += destComponents;
        }
    }

    bool convertRow(const uchar *source, Texture::Format sourceFormat,
        uchar *dest, Texture::Format destFormat, int pixels)
    {
        if (!source || !dest)
            return false;

        const auto sourceDataType = getTextureDataType(sourceFormat);
        const auto destDataType = getTextureDataType(destFormat);
        const auto sourceComponents = getTextureComponentCount(sourceFormat);
        const auto destComponents = getTextureComponentCount(destFormat);

#define ADD(SOURCE_TYPE, SOURCE, DEST_TYPE, DEST, SHIFT)                       \
    if (sourceDataType == TextureDataType::SOURCE_TYPE                         \
        && destDataType == TextureDataType::DEST_TYPE) {                       \
        convert<SOURCE, DEST, SHIFT>(reinterpret_cast<const SOURCE *>(source), \
            reinterpret_cast<DEST *>(dest), pixels, sourceComponents,          \
            destComponents);                                                   \
        return true;                                                           \
    }
        ADD(Uint8, uint8_t, Uint8, uint8_t, 0)
        ADD(Uint8, uint8_t, Uint16, uint16_t, 8)
        ADD(Uint8, uint8_t, Uint32, uint32_t, 16)
        ADD(Uint8, uint8_t, Int8, int8_t, -1)
        ADD(Uint8, uint8_t, Int16, int16_t, 7)
        ADD(Uint8, uint8_t, Int32, int32_t, 15)

        ADD(Uint16, uint16_t, Uint8, uint8_t, -8)
        ADD(Uint16, uint16_t, Uint16, uint16_t, 0)
        ADD(Uint16, uint16_t, Uint32, uint32_t, 8)
        ADD(Uint16, uint16_t, Int8, int8_t, -9)
        ADD(Uint16, uint16_t, Int16, int16_t, -1)
        ADD(Uint16, uint16_t, Int32, int32_t, 7)

        ADD(Uint32, uint32_t, Uint8, uint8_t, -16)
        ADD(Uint32, uint32_t, Uint16, uint16_t, -8)
        ADD(Uint32, uint32_t, Uint32, uint32_t, 0)
        ADD(Uint32, uint32_t, Int8, int8_t, -17)
        ADD(Uint32, uint32_t, Int16, int16_t, -9)
        ADD(Uint32, uint32_t, Int32, int32_t, -1)

        ADD(Int8, int8_t, Float32, float, -7)
        ADD(Int16, int16_t, Float32, float, -15)
        ADD(Int32, int32_t, Float32, float, -31)

        ADD(Uint8, uint8_t, Float32, float, -8)
        ADD(Uint16, uint16_t, Float32, float, -16)
        ADD(Uint32, uint32_t, Float32, float, -32)

        ADD(Float32, float, Int8, int8_t, 7)
        ADD(Float32, float, Int16, int16_t, 15)
        ADD(Float32, float, Int32, int32_t, 31)

        ADD(Float32, float, Uint8, uint8_t, 8)
        ADD(Float32, float, Uint16, uint16_t, 16)
        ADD(Float32, float, Uint32, uint32_t, 32)
#undef ADD
        return false;
    }

    bool resizePlane(const uchar *source, Texture::Format format, uchar *dest,
        int sourceWidth, int sourceHeight, int sourceStride, int destWidth,
        int destHeight, int destStride)
    {
        if (!source || !dest || destWidth <= 0 || destHeight <= 0)
            return false;

        auto pixelLayout = stbir_pixel_layout{ };
        switch (getTextureComponentCount(format)) {
        case 1:  pixelLayout = STBIR_1CHANNEL; break;
        case 2:  pixelLayout = STBIR_2CHANNEL; break;
        case 3:  pixelLayout = STBIR_RGB; break;
        case 4:  pixelLayout = STBIR_RGBA; break;
        default: return { };
        }

        auto dataType = stbir_datatype{ };
        switch (getTextureDataType(format)) {
        case TextureDataType::Packed:
        case TextureDataType::Compressed:
        case TextureDataType::Int8:
        case TextureDataType::Int16:
        case TextureDataType::Int32:      return { };
        case TextureDataType::Uint8:      dataType = STBIR_TYPE_UINT8_SRGB; break;
        case TextureDataType::Uint16:     dataType = STBIR_TYPE_UINT16; break;
        case TextureDataType::Uint32:     return { };
        case TextureDataType::Float16:    dataType = STBIR_TYPE_FLOAT; break;
        case TextureDataType::Float32:    dataType = STBIR_TYPE_HALF_FLOAT; break;
        }
        const auto filter = STBIR_FILTER_DEFAULT;
        const auto edgeMode = STBIR_EDGE_CLAMP;
        return stbir_resize(source, sourceWidth, sourceHeight, sourceStride,
            dest, destWidth, destHeight, destStride, pixelLayout, dataType,
            edgeMode, filter);
    }

    QImage flipImage(QImage &&image)
    {
#if (QT_VERSION >= QT_VERSION_CHECK(6, 9, 0))
        image = image.flipped(Qt::Vertical);
#else
        image = std::move(image).mirrored();
#endif
        return image;
    }
} // namespace

bool isMultisampleTarget(Texture::Target target)
{
    return (target == TT::Target2DMultisample
        || target == TT::Target2DMultisampleArray);
}

bool isCubemapTarget(Texture::Target target)
{
    return (target == TT::TargetCubeMap || target == TT::TargetCubeMapArray);
}

TextureSampleType getTextureSampleType(Texture::Format format)
{
    switch (format) {
    case TF::SRGB8:
    case TF::SRGB8_Alpha8: return TextureSampleType::Normalized_sRGB;

    case TF::R16F:
    case TF::RG16F:
    case TF::RGB16F:
    case TF::RGBA16F:
    case TF::R32F:
    case TF::RG32F:
    case TF::RGB32F:
    case TF::RGBA32F:
    case TF::RGB9E5:
    case TF::RG11B10F: return TextureSampleType::Float;

    case TF::R8U:
    case TF::RG8U:
    case TF::RGB8U:
    case TF::RGBA8U:
    case TF::S8:     return TextureSampleType::Uint8;

    case TF::R16U:
    case TF::RG16U:
    case TF::RGB16U:
    case TF::RGBA16U: return TextureSampleType::Uint16;

    case TF::R32U:
    case TF::RG32U:
    case TF::RGB32U:
    case TF::RGBA32U: return TextureSampleType::Uint32;

    case TF::R8I:
    case TF::RG8I:
    case TF::RGB8I:
    case TF::RGBA8I: return TextureSampleType::Int8;

    case TF::R16I:
    case TF::RG16I:
    case TF::RGB16I:
    case TF::RGBA16I: return TextureSampleType::Int16;

    case TF::R32I:
    case TF::RG32I:
    case TF::RGB32I:
    case TF::RGBA32I: return TextureSampleType::Int32;

    case TF::RGB10A2: return TextureSampleType::Uint_10_10_10_2;

    default: return TextureSampleType::Normalized;
    }
}

TextureDataType getTextureDataType(Texture::Format format)
{
    switch (format) {
    case TF::R8_UNorm:
    case TF::RG8_UNorm:
    case TF::RGB8_UNorm:
    case TF::RGBA8_UNorm:
    case TF::SRGB8:
    case TF::SRGB8_Alpha8:
    case TF::R8U:
    case TF::RG8U:
    case TF::RGB8U:
    case TF::RGBA8U:
    case TF::S8:           return TextureDataType::Uint8;

    case TF::R16_UNorm:
    case TF::RG16_UNorm:
    case TF::RGB16_UNorm:
    case TF::RGBA16_UNorm:
    case TF::R16U:
    case TF::RG16U:
    case TF::RGB16U:
    case TF::RGBA16U:
    case TF::D16:          return TextureDataType::Uint16;

    case TF::R8_SNorm:
    case TF::RG8_SNorm:
    case TF::RGB8_SNorm:
    case TF::RGBA8_SNorm:
    case TF::R8I:
    case TF::RG8I:
    case TF::RGB8I:
    case TF::RGBA8I:      return TextureDataType::Int8;

    case TF::R16_SNorm:
    case TF::RG16_SNorm:
    case TF::RGB16_SNorm:
    case TF::RGBA16_SNorm:
    case TF::R16I:
    case TF::RG16I:
    case TF::RGB16I:
    case TF::RGBA16I:      return TextureDataType::Int16;

    case TF::R32U:
    case TF::RG32U:
    case TF::RGB32U:
    case TF::RGBA32U:
    case TF::D32:     return TextureDataType::Uint32;

    case TF::R32I:
    case TF::RG32I:
    case TF::RGB32I:
    case TF::RGBA32I: return TextureDataType::Int32;

    case TF::R16F:
    case TF::RG16F:
    case TF::RGB16F:
    case TF::RGBA16F: return TextureDataType::Float16;

    case TF::R32F:
    case TF::RG32F:
    case TF::RGB32F:
    case TF::RGBA32F:
    case TF::D32F:    return TextureDataType::Float32;

    case TF::RGB9E5:
    case TF::RG11B10F:
    case TF::RG3B2:
    case TF::R5G6B5:
    case TF::RGB5A1:
    case TF::RGBA4:
    case TF::RGB10A2:  return TextureDataType::Packed;

    default: return TextureDataType::Compressed;
    }
}

int getTextureDataSize(Texture::Format format)
{
    switch (getTextureDataType(format)) {
    case TextureDataType::Int8:       return 1;
    case TextureDataType::Int16:      return 2;
    case TextureDataType::Int32:      return 4;
    case TextureDataType::Uint8:      return 1;
    case TextureDataType::Uint16:     return 2;
    case TextureDataType::Uint32:     return 4;
    case TextureDataType::Float16:    return 2;
    case TextureDataType::Float32:    return 4;
    case TextureDataType::Packed:     return 0;
    case TextureDataType::Compressed: return 0;
    }
    return 0;
}

int getTextureComponentCount(Texture::Format format)
{
    switch (format) {
    case TF::R8_UNorm:
    case TF::R8_SNorm:
    case TF::R16_UNorm:
    case TF::R16_SNorm:
    case TF::R8U:
    case TF::R8I:
    case TF::R16U:
    case TF::R16I:
    case TF::R32U:
    case TF::R32I:
    case TF::R16F:
    case TF::R32F:
    case TF::D16:
    case TF::D24:
    case TF::D32:
    case TF::D32F:
    case TF::D24S8:
    case TF::D32FS8X24:
    case TF::S8:
    case TF::R_ATI1N_UNorm:
    case TF::R_ATI1N_SNorm:
    case TF::R11_EAC_UNorm:
    case TF::R11_EAC_SNorm: return 1;

    case TF::RG8_UNorm:
    case TF::RG8_SNorm:
    case TF::RG16_UNorm:
    case TF::RG16_SNorm:
    case TF::RG8U:
    case TF::RG8I:
    case TF::RG16U:
    case TF::RG16I:
    case TF::RG32U:
    case TF::RG32I:
    case TF::RG16F:
    case TF::RG32F:
    case TF::RG_ATI2N_UNorm:
    case TF::RG_ATI2N_SNorm:
    case TF::RGB_BP_UNSIGNED_FLOAT:
    case TF::RGB_BP_SIGNED_FLOAT:
    case TF::RG11_EAC_UNorm:
    case TF::RG11_EAC_SNorm:        return 2;

    case TF::RGB8_UNorm:
    case TF::RGB8_SNorm:
    case TF::RGB16_UNorm:
    case TF::RGB16_SNorm:
    case TF::RGB8U:
    case TF::RGB8I:
    case TF::RGB16U:
    case TF::RGB16I:
    case TF::RGB32U:
    case TF::RGB32I:
    case TF::RGB16F:
    case TF::RGB32F:
    case TF::SRGB8:
    case TF::SRGB_DXT1:
    case TF::RGB9E5:
    case TF::RG11B10F:
    case TF::RG3B2:
    case TF::R5G6B5:
    case TF::RGB_DXT1:
    case TF::RGB8_ETC2:
    case TF::SRGB8_ETC2:  return 3;

    default: return 4;
    }
}

int getTextureStride(Texture::Format format)
{
    switch (format) {
    case TF::RG3B2: return 1;

    case TF::R5G6B5:
    case TF::RGB5A1:
    case TF::RGBA4: return 2;

    case TF::RGB9E5:
    case TF::RG11B10F:
    case TF::RGB10A2:
    case TF::D24:
    case TF::D24S8: return 4;

    case TF::D32FS8X24: return 8;

    case TF::RGB_DXT1:
    case TF::RGBA_DXT1:
    case TF::R_ATI1N_UNorm:
    case TF::R_ATI1N_SNorm:
    case TF::R11_EAC_UNorm:
    case TF::R11_EAC_SNorm:
    case TF::RGB8_ETC1:
    case TF::RGB8_ETC2:
    case TF::SRGB8_ETC2:
    case TF::RGB8_PunchThrough_Alpha1_ETC2:
    case TF::SRGB8_PunchThrough_Alpha1_ETC2:
    case TF::SRGB_DXT1:
    case TF::SRGB_Alpha_DXT1: return 8;

    case TF::RGBA_DXT3:
    case TF::RGBA_DXT5:
    case TF::RG_ATI2N_UNorm:
    case TF::RG_ATI2N_SNorm:
    case TF::RGB_BP_UNSIGNED_FLOAT:
    case TF::RGB_BP_SIGNED_FLOAT:
    case TF::RGB_BP_UNorm:
    case TF::RG11_EAC_UNorm:
    case TF::RG11_EAC_SNorm:
    case TF::RGBA8_ETC2_EAC:
    case TF::SRGB8_Alpha8_ETC2_EAC:
    case TF::RGBA_ASTC_4x4:
    case TF::RGBA_ASTC_5x4:
    case TF::RGBA_ASTC_5x5:
    case TF::RGBA_ASTC_6x5:
    case TF::RGBA_ASTC_6x6:
    case TF::RGBA_ASTC_8x5:
    case TF::RGBA_ASTC_8x6:
    case TF::RGBA_ASTC_8x8:
    case TF::RGBA_ASTC_10x5:
    case TF::RGBA_ASTC_10x6:
    case TF::RGBA_ASTC_10x8:
    case TF::RGBA_ASTC_10x10:
    case TF::RGBA_ASTC_12x10:
    case TF::RGBA_ASTC_12x12:
    case TF::SRGB8_Alpha8_ASTC_4x4:
    case TF::SRGB8_Alpha8_ASTC_5x4:
    case TF::SRGB8_Alpha8_ASTC_5x5:
    case TF::SRGB8_Alpha8_ASTC_6x5:
    case TF::SRGB8_Alpha8_ASTC_6x6:
    case TF::SRGB8_Alpha8_ASTC_8x5:
    case TF::SRGB8_Alpha8_ASTC_8x6:
    case TF::SRGB8_Alpha8_ASTC_8x8:
    case TF::SRGB8_Alpha8_ASTC_10x5:
    case TF::SRGB8_Alpha8_ASTC_10x6:
    case TF::SRGB8_Alpha8_ASTC_10x8:
    case TF::SRGB8_Alpha8_ASTC_10x10:
    case TF::SRGB8_Alpha8_ASTC_12x10:
    case TF::SRGB8_Alpha8_ASTC_12x12:
    case TF::SRGB_Alpha_DXT3:
    case TF::SRGB_Alpha_DXT5:
    case TF::SRGB_BP_UNorm: return 16;

    default:
        return getTextureDataSize(format)
            * getTextureComponentCount(format);
    }
}

bool operator==(const TextureData &a, const TextureData &b)
{
    if (a.format() != b.format() || a.width() != b.width()
        || a.height() != b.height() || a.depth() != b.depth()
        || a.levels() != b.levels() || a.layers() != b.layers()
        || a.faces() != b.faces() || a.rowOrder() != b.rowOrder())
        return false;

    if (a.isSharedWith(b))
        return true;

    for (auto level = 0; level < a.levels(); ++level)
        for (auto layer = 0; layer < a.layers(); ++layer)
            for (auto face = 0; face < a.faces(); ++face) {
                const auto da = a.getData(level, layer, face);
                const auto db = b.getData(level, layer, face);
                if (da == db)
                    continue;
                const auto sa = a.getImageSize(level);
                const auto sb = b.getImageSize(level);
                if (sa != sb
                    || std::memcmp(da, db, static_cast<size_t>(sa)) != 0)
                    return false;
            }
    return true;
}

bool TextureData::isSharedWith(const TextureData &other) const
{
    return (mKtxTexture == other.mKtxTexture);
}

bool operator!=(const TextureData &a, const TextureData &b)
{
    return !(a == b);
}

bool TextureData::canGenerateMipmaps(Texture::Target target, Texture::Format format)
{
    return supportsMipGeneration(target, format);
}

std::array<int, 3> TextureData::extent(Texture::Target target,
    int width, int height, int depth)
{
    const auto kind = getKind(target, Texture::Format::NoFormat);
    width = std::max(width, 1);
    height = kind.dimensions < 2 ? 1 : std::max(height, 1);
    depth = kind.dimensions < 3 ? 1 : std::max(depth, 1);
    return { width, kind.cubeMap ? width : height, depth };
}

int TextureData::maximumLevels(Texture::Target target, int samples,
    int width, int height, int depth)
{
    if (samples > 1 || target == TT::TargetRectangle
        || target == TT::Target2DMultisample || target == TT::Target2DMultisampleArray)
        return 1;
    return fullLevelCount(width, height, depth);
}

int TextureData::automaticLevels(Texture::Target target, Texture::Format format,
    int maximum) const
{
    if (isPlainImage() && canGenerateMipmaps(target, format))
        return maximum;
    return std::clamp(levels(), 1, maximum);
}

int TextureData::fullLevelCount(int width, int height, int depth)
{
    auto count = 0;
    for (auto n = std::max({ width, height, depth }); n > 0; n >>= 1)
        ++count;
    return count;
}

bool TextureData::create(Texture::Target target, Texture::Format format,
    int width, int height, int depth, int layers, int levels)
{
    if (width <= 0 || height <= 0 || depth <= 0 || layers <= 0)
        return false;

    auto createInfo = ktxTextureCreateInfo{ };
    createInfo.glInternalformat = format;
    createInfo.baseWidth = static_cast<ktx_uint32_t>(width);
    createInfo.baseHeight = 1;
    createInfo.baseDepth = 1;
    createInfo.numLayers = 1;
    createInfo.numFaces = 1;
    createInfo.isArray = KTX_FALSE;

    Q_ASSERT(!isMultisampleTarget(target));

    switch (target) {
    case TT::Target1DArray:
        createInfo.isArray = KTX_TRUE;
        createInfo.numLayers = static_cast<ktx_uint32_t>(layers);
        [[fallthrough]];
    case TT::Target1D: createInfo.numDimensions = 1; break;

    case TT::Target2DArray:
        createInfo.isArray = KTX_TRUE;
        createInfo.numLayers = static_cast<ktx_uint32_t>(layers);
        [[fallthrough]];
    case TT::Target2D:
    case TT::TargetRectangle:
        createInfo.numDimensions = 2;
        createInfo.baseHeight = static_cast<ktx_uint32_t>(height);
        break;

    case TT::Target3D:
        createInfo.numDimensions = 3;
        createInfo.baseHeight = static_cast<ktx_uint32_t>(height);
        createInfo.baseDepth = static_cast<ktx_uint32_t>(depth);
        break;

    case TT::TargetCubeMapArray:
        createInfo.isArray = KTX_TRUE;
        createInfo.numLayers = static_cast<ktx_uint32_t>(layers);
        [[fallthrough]];
    case TT::TargetCubeMap:
        createInfo.baseHeight = createInfo.baseWidth;
        createInfo.numDimensions = 2;
        createInfo.numFaces = 6;
        break;

    default: return false;
    }

    if (levels < 1 || levels > fullLevelCount(width, height, depth))
        return false;
    createInfo.numLevels = static_cast<ktx_uint32_t>(levels);
    mPlainImage = false;

    auto texture = std::add_pointer_t<ktxTexture1>{ };
    if (ktxTexture1_Create(&createInfo, KTX_TEXTURE_CREATE_ALLOC_STORAGE,
            &texture)
        == KTX_SUCCESS) {
        fixFormat(*texture);
        mKtxTexture.reset(ktxTexture(texture),
            [](ktxTexture *tex) { ktxTexture_Destroy(tex); });
        mRowOrder = RowOrder::TopToBottom;
        return true;
    }
    return false;
}

TextureData TextureData::convert(Texture::Format destFormat) const
{
    const auto sourceFormat = format();
    if (sourceFormat == destFormat)
        return *this;

    auto copy = TextureData();
    if (!copy.create(getTarget(), destFormat, width(), height(), depth(),
            layers(), levels()))
        return { };

    for (auto level = 0; level < levels(); ++level) {
        const auto sourceStride = getLevelStride(level);
        const auto destStride = copy.getLevelStride(level);
        for (auto layer = 0; layer < layers(); ++layer)
            for (auto face = 0; face < getLevelDepth(level) * faces(); ++face) {
                const auto *source = getData(level, layer, face);
                auto *dest = copy.getWriteonlyData(level, layer, face);
                if (!source || !dest)
                    return { };
                for (auto row = 0; row < getLevelHeight(level); ++row)
                    if (!convertRow(source + sourceStride * row, sourceFormat,
                            dest + row * destStride, destFormat, getLevelWidth(level)))
                        return { };
            }
    }
    copy.setRowOrder(rowOrder());
    return copy;
}

TextureData TextureData::resize(int width, int height, int depth,
    int layers) const
{
    if (depth != this->depth() || layers != this->layers())
        return { };
    if (width == this->width() && height == this->height())
        return *this;

    auto copy = TextureData();
    if (!copy.create(getTarget(), format(), width, height, depth, layers,
            std::min(levels(), fullLevelCount(width, height, depth))))
        return { };

    for (auto level = 0; level < copy.levels(); ++level)
        for (auto layer = 0; layer < layers; ++layer)
            for (auto face = 0; face < getLevelDepth(level) * faces(); ++face)
                if (!resizePlane(getData(level, layer, face), format(),
                        copy.getWriteonlyData(level, layer, face),
                        getLevelWidth(level), getLevelHeight(level),
                        getLevelStride(level), copy.getLevelWidth(level),
                        copy.getLevelHeight(level), copy.getLevelStride(level)))
                    return { };

    copy.setRowOrder(rowOrder());
    return copy;
}

TextureData TextureData::reoriented(RowOrder rowOrder) const
{
    if (rowOrder == mRowOrder)
        return *this;

    auto copy = TextureData{ };
    if (!copy.create(getTarget(), format(), width(), height(), depth(),
            layers(), levels()))
        return { };

    for (auto level = 0; level < levels(); ++level) {
        const auto stride = getLevelStride(level);
        const auto levelHeight = getLevelHeight(level);
        for (auto layer = 0; layer < layers(); ++layer)
            for (auto face = 0; face < getLevelDepth(level) * faces(); ++face) {
                const auto *source = getData(level, layer, face);
                auto *dest = copy.getWriteonlyData(level, layer, face);
                if (!source || !dest || isCompressed())
                    return { };
                for (auto y = 0; y < levelHeight; ++y)
                    std::memcpy(dest + y * stride,
                        source + (levelHeight - y - 1) * stride,
                        static_cast<size_t>(stride));
            }
    }
    copy.setRowOrder(rowOrder);
    return copy;
}

TextureData TextureData::convert(Texture::Format format, int width, int height,
    int depth, int layers, RowOrder rowOrder) const
{
    auto converted = convert(format);
    if (converted.isNull())
        return { };
    converted = converted.resize(width, height, depth, layers);
    return converted.reoriented(rowOrder);
}

bool TextureData::loadKtx(const QString &fileName)
{
    if (!fileName.endsWith(".ktx2", Qt::CaseInsensitive)
        && !fileName.endsWith(".ktx", Qt::CaseInsensitive))
        return false;

    auto f = std::fopen(qUtf8Printable(fileName), "rb");
    if (!f)
        return false;
    auto guard = qScopeGuard([&]() { std::fclose(f); });

    auto texturePtr = std::add_pointer_t<ktxTexture>{ };
    if (ktxTexture_CreateFromStdioStream(f,
            KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &texturePtr)
        != KTX_SUCCESS)
        return false;

    auto texture = std::shared_ptr<ktxTexture>(texturePtr,
        [](ktxTexture *tex) { ktxTexture_Destroy(tex); });

    if (ktxTexture_NeedsTranscoding(texture.get())) {
        if (texture->classId != ktxTexture2_c)
            return false;

        const auto target = (ktxTexture_IsHDR(texture.get())
                ? KTX_TTF_BC6HU
                : KTX_TTF_BC7_RGBA);
        if (ktxTexture2_TranscodeBasis(asTexture2(texture.get()), target, 0)
            != KTX_SUCCESS) {
            return false;
        }
    }
    if (getTextureFormat(*texture) == TF::NoFormat)
        return false;

    mKtxTexture = std::move(texture);
    mKtxTexture->generateMipmaps = KTX_FALSE;
    mRowOrder = (mKtxTexture->orientation.y == KTX_ORIENT_Y_UP
            ? RowOrder::BottomToTop
            : RowOrder::TopToBottom);

    return true;
}

bool TextureData::loadOpenImageIO(const QString &fileName)
{
#if !defined(OPENIMAGEIO_ENABLED)
    return false;
#else // OPENIMAGEIO_ENABLED
    using namespace OIIO;

    auto config = ImageSpec();
    config["oiio:UnassociatedAlpha"] = 1;
    auto input = ImageInput::open(qUtf8Printable(fileName), &config);
    if (!input) {
        OIIO::geterror();
        return false;
    }
    using F = Texture::Format;
    const auto spec = input->spec();

    const auto channel = [&](auto c1, auto c2, auto c3, auto c4) {
        switch (spec.nchannels) {
        case 1: return c1;
        case 2: return c2;
        case 3: return c3;
        case 4: return c4;
        }
        return F::NoFormat;
    };
    const auto format = [&]() {
        switch (spec.format.basetype) {
        case TypeDesc::UINT8:
            return channel(F::R8_UNorm, F::RG8_UNorm, F::RGB8_UNorm,
                F::RGBA8_UNorm);
        case TypeDesc::INT8:
            return channel(F::R8_SNorm, F::RG8_SNorm, F::RGB8_SNorm,
                F::RGBA8_SNorm);
        case TypeDesc::UINT16:
            return channel(F::R16_UNorm, F::RG16_UNorm, F::RGB16_UNorm,
                F::RGBA16_UNorm);
        case TypeDesc::INT16:
            return channel(F::R16_SNorm, F::RG16_SNorm, F::RGB16_SNorm,
                F::RGBA16_SNorm);
        case TypeDesc::UINT32:
            return channel(F::R32U, F::RG32U, F::RGB32U, F::RGBA32U);
        case TypeDesc::INT32:
            return channel(F::R32I, F::RG32I, F::RGB32I, F::RGBA32I);
        //case TypeDesc::UINT64: return channel(F::R64U, F::RG64U, F::RGB64U, F::RGBA64U);
        //case TypeDesc::INT64: return channel(F::R64I, F::RG64I, F::RGB64I, F::RGBA64I);
        case TypeDesc::HALF:
            return channel(F::R16F, F::RG16F, F::RGB16F, F::RGBA16F);
        case TypeDesc::FLOAT:
            return channel(F::R32F, F::RG32F, F::RGB32F, F::RGBA32F);
            //case TypeDesc::TOUBLE: return channel(F::R64F, F::RG64F, F::RGB64F, F::RGBA64F);
        }
        return F::NoFormat;
    }();
    const auto target = (spec.depth > 1 ? TT::Target3D : TT::Target2D);
    auto count = 1;
    const auto maximum = fullLevelCount(spec.width, spec.height, spec.depth);
    while (count < maximum && input->seek_subimage(0, count)) {
        const auto &mip = input->spec();
        if (mip.width != std::max(spec.width >> count, 1)
            || mip.height != std::max(spec.height >> count, 1)
            || mip.depth != std::max(spec.depth >> count, 1)
            || mip.nchannels != spec.nchannels)
            return false;
        ++count;
    }
    if (!create(target, format, spec.width, spec.height, spec.depth, 1, count))
        return false;
    for (auto level = 0; level < count; ++level)
        if (!input->read_image(0, level, 0, -1, spec.format,
                getWriteonlyData(level, 0, 0), OIIO::AutoStride,
                getLevelStride(level)))
            return false;

    return true;
#endif // OPENIMAGEIO_ENABLED
}

bool TextureData::loadQImage(const QString &fileName)
{
    auto imageReader = QImageReader(fileName);
    imageReader.setAutoTransform(true);
    imageReader.setAllocationLimit(0);

    auto image = QImage();
    if (!imageReader.read(&image))
        return false;

    return loadQImage(std::move(image));
}

bool TextureData::loadQImage(QImage image)
{
    image = std::move(image).convertToFormat(
        getNextNativeImageFormat(image.format()));

    if (!create(TT::Target2D, getTextureFormat(image.format()), image.width(),
            image.height(), 1, 1))
        return false;

    if (static_cast<int>(image.sizeInBytes()) != getImageSize(0))
        return false;

    auto *dest = getWriteonlyData(0, 0, 0);
    std::memcpy(dest, image.constBits(), static_cast<size_t>(getImageSize(0)));
    return true;
}

bool TextureData::loadPfm(const QString &fileName)
{
    if (!fileName.endsWith(".pfm", Qt::CaseInsensitive))
        return false;

    auto f = std::fopen(qUtf8Printable(fileName), "rb");
    if (!f)
        return false;
    auto guard = qScopeGuard([&]() { std::fclose(f); });

    auto c0 = char{ };
    auto c1 = char{ };
    auto read = static_cast<size_t>(std::fscanf(f, "%c%c\n", &c0, &c1));
    if (c0 != 'P' || read != 2)
        return false;

    auto channels = 3;
    if (c1 != 'F') {
        if (c1 != 'f')
            return false;
        channels = 1;
    }
    auto width = 0;
    auto height = 0;
    auto scale = 1.0;
    if (fscanf(f, "%d %d\n", &width, &height) != 2
        || std::fscanf(f, "%lf\n", &scale) != 1 || std::fscanf(f, "\n") != 0)
        return false;

    auto endianness = QSysInfo::BigEndian;
    if (scale < 0) {
        endianness = QSysInfo::LittleEndian;
        scale = -scale;
    }
    const auto format = (channels == 3 ? TF::RGB32F : TF::R32F);
    if (!create(TT::Target2D, format, width, height, 1, 1))
        return false;
    const auto size = static_cast<size_t>(getImageSize(0));
    const auto data = getWriteonlyData(0, 0, 0);

    if (endianness == QSysInfo::ByteOrder) {
        read = std::fread(data, 1, size, f);
    } else {
        auto buffer = QByteArray(getImageSize(0), 0);
        read = std::fread(buffer.data(), 1, size, f);
        if (endianness == QSysInfo::LittleEndian) {
            qFromLittleEndian<float>(buffer.data(), size / 4, data);
        } else {
            qFromBigEndian<float>(buffer.data(), size / 4, data);
        }
    }
    return (read == size);
}

bool TextureData::load(const QString &fileName)
{
    mPlainImage = false;
    if (loadKtx(fileName) || loadDDS(fileName))
        return true;
    if (!loadPfm(fileName) && !loadOpenImageIO(fileName) && !loadQImage(fileName))
        return false;
    mPlainImage = levels() == 1;
    return true;
}

bool TextureData::saveKtx(const QString &fileName)
{
    if (isNull())
        return false;

    const auto writeKtx2 = fileName.endsWith(".ktx2", Qt::CaseInsensitive);
    const auto writeKtx1 = fileName.endsWith(".ktx", Qt::CaseInsensitive);
    if ((!writeKtx1 && !writeKtx2)
        || (writeKtx1 && mKtxTexture->classId != ktxTexture1_c))
        return false;

    auto *texture = mKtxTexture.get();
    texture->orientation.y = (rowOrder() == RowOrder::BottomToTop
            ? KTX_ORIENT_Y_UP
            : KTX_ORIENT_Y_DOWN);

    ktxHashList_DeleteKVPair(&texture->kvDataHead, KTX_ORIENTATION_KEY);

    auto orientation = std::array<char, 16>{ };
    auto orientationSize = 0u;
    if (texture->classId == ktxTexture1_c) {
        switch (texture->numDimensions) {
        case 1:
            orientationSize = static_cast<unsigned int>(
                std::snprintf(orientation.data(), orientation.size(),
                    KTX_ORIENTATION1_FMT, texture->orientation.x));
            break;
        case 2:
            orientationSize = static_cast<unsigned int>(std::snprintf(
                orientation.data(), orientation.size(), KTX_ORIENTATION2_FMT,
                texture->orientation.x, texture->orientation.y));
            break;
        case 3:
            orientationSize = static_cast<unsigned int>(
                std::snprintf(orientation.data(), orientation.size(),
                    KTX_ORIENTATION3_FMT, texture->orientation.x,
                    texture->orientation.y, texture->orientation.z));
            break;
        default: return false;
        }
    } else {
        orientation[0] = static_cast<char>(texture->orientation.x);
        if (texture->numDimensions >= 2)
            orientation[1] = static_cast<char>(texture->orientation.y);
        if (texture->numDimensions >= 3)
            orientation[2] = static_cast<char>(texture->orientation.z);
        orientationSize = texture->numDimensions;
    }

    if (ktxHashList_AddKVPair(&texture->kvDataHead, KTX_ORIENTATION_KEY,
            orientationSize + 1, orientation.data())
        != KTX_SUCCESS)
        return false;

    if (writeKtx2) {
        if (texture->classId == ktxTexture1_c)
            return (ktxTexture1_WriteKTX2ToNamedFile(asTexture1(texture),
                        qUtf8Printable(fileName))
                == KTX_SUCCESS);
        return (ktxTexture_WriteToNamedFile(texture, qUtf8Printable(fileName))
            == KTX_SUCCESS);
    }

    return (ktxTexture_WriteToNamedFile(texture, qUtf8Printable(fileName))
        == KTX_SUCCESS);
}

bool TextureData::savePfm(const QString &fileName) const
{
    if (!fileName.endsWith(".pfm", Qt::CaseInsensitive))
        return false;

    // TODO
    return false;
}

bool TextureData::saveOpenImageIO(const QString &fileName) const
{
#if !defined(OPENIMAGEIO_ENABLED)
    return false;
#else // OPENIMAGEIO_ENABLED
    using namespace OIIO;

    const auto typeDesc = [&]() {
        switch (getTextureDataType(format())) {
        case TextureDataType::Uint8:      return TypeDesc::UINT8;
        case TextureDataType::Int8:       return TypeDesc::INT8;
        case TextureDataType::Uint16:     return TypeDesc::UINT16;
        case TextureDataType::Int16:      return TypeDesc::INT16;
        case TextureDataType::Uint32:     return TypeDesc::UINT32;
        case TextureDataType::Int32:      return TypeDesc::INT32;
        case TextureDataType::Float16:    return TypeDesc::HALF;
        case TextureDataType::Float32:    return TypeDesc::FLOAT;
        case TextureDataType::Packed:     return TypeDesc::NONE;
        case TextureDataType::Compressed: return TypeDesc::NONE;
        }
        return TypeDesc::NONE;
    }();
    if (typeDesc == TypeDesc::NONE)
        return false;

    auto output = ImageOutput::create(qUtf8Printable(fileName));
    const auto guard = qScopeGuard([]() { OIIO::geterror(); });
    if (!output)
        return false;

    const auto channelCount = getTextureComponentCount(format());
    const auto spec = ImageSpec(width(), height(), channelCount, typeDesc);
    if (!output->open(qUtf8Printable(fileName), spec))
        return false;
    const auto flipRows = (rowOrder() == RowOrder::BottomToTop);
    const auto stride = getLevelStride(0);
    const auto *data = getData(0, 0, 0)
        + (flipRows ? (height() - 1) * stride : 0);
    const auto yStride = static_cast<stride_t>(flipRows ? -stride : stride);
    if (!output->write_image(typeDesc, data, AutoStride, yStride, AutoStride))
        return false;
    return true;
#endif // OPENIMAGEIO_ENABLED
}

bool TextureData::saveQImage(const QString &fileName) const
{
    auto image = toImage();
    if (image.isNull())
        return false;

    const auto flipRows = (rowOrder() == RowOrder::BottomToTop);
    if (flipRows)
        image = flipImage(std::move(image));

    const auto hasExtension = !QFileInfo(fileName).suffix().isEmpty();
    return image.save(fileName, hasExtension ? nullptr : "PNG");
}

bool TextureData::save(const QString &fileName)
{
    return saveKtx(fileName) || saveDDS(fileName) || savePfm(fileName)
        || saveOpenImageIO(fileName) || saveQImage(fileName);
}

bool TextureData::isNull() const
{
    return (mKtxTexture == nullptr);
}

bool TextureData::isConvertibleToImage() const
{
    if (depth() > 1 || layers() > 1 || isCubemap())
        return false;

    return getImageFormat(pixelFormat(), pixelType()) != QImage::Format_Invalid;
}

QImage TextureData::toImage() const
{
    if (!isConvertibleToImage())
        return { };

    const auto imageFormat = getImageFormat(pixelFormat(), pixelType());
    if (imageFormat == QImage::Format_Invalid)
        return { };

    auto image = QImage(width(), height(), imageFormat);
    if (static_cast<int>(image.sizeInBytes()) != getImageSize(0))
        return { };

    std::memcpy(image.bits(), getData(0, 0, 0),
        static_cast<size_t>(getImageSize(0)));

    return image;
}

bool TextureData::isArray() const
{
    return (!isNull() && mKtxTexture->isArray);
}

bool TextureData::isCubemap() const
{
    return (!isNull() && mKtxTexture->isCubemap);
}

bool TextureData::isCompressed() const
{
    return (!isNull() && mKtxTexture->isCompressed);
}

int TextureData::dimensions() const
{
    return (isNull() ? 0 : static_cast<int>(mKtxTexture->numDimensions));
}

Texture::Target TextureData::getTarget(int samples) const
{
    Q_ASSERT(mKtxTexture);
    if (!mKtxTexture)
        return { };
    const auto &texture = *mKtxTexture;
    if (texture.isCubemap)
        return (texture.isArray ? TT::TargetCubeMapArray : TT::TargetCubeMap);
    switch (texture.numDimensions) {
    case 1: return (texture.isArray ? TT::Target1DArray : TT::Target1D);
    case 2:
        if (samples > 1)
            return (texture.isArray ? TT::Target2DMultisampleArray
                                    : TT::Target2DMultisample);
        return (texture.isArray ? TT::Target2DArray : TT::Target2D);
    case 3: return TT::Target3D;
    }
    return { };
}

Texture::Format TextureData::format() const
{
    return (isNull() ? TF::NoFormat : getTextureFormat(*mKtxTexture));
}

uint32_t TextureData::pixelFormat() const
{
    if (isNull())
        return NoSourceFormat;
    if (mKtxTexture->classId == ktxTexture1_c)
        return asTexture1(mKtxTexture.get())->glFormat;
    if (isCompressed())
        return NoSourceFormat;

    using VF = VulkanFormat;
    const auto vkFormat =
        static_cast<VF>(asTexture2(mKtxTexture.get())->vkFormat);
    switch (vkFormat) {
    case VF::A1R5G5B5_UNORM_PACK16:
    case VF::A2R10G10B10_UNORM_PACK32: return BGRA;
    case VF::R5G6B5_UNORM_PACK16:
    case VF::B10G11R11_UFLOAT_PACK32:
    case VF::E5B9G9R9_UFLOAT_PACK32:   return RGB;
    case VF::R4G4B4A4_UNORM_PACK16:
    case VF::A2B10G10R10_UNORM_PACK32: return RGBA;
    case VF::D16_UNORM:
    case VF::X8_D24_UNORM_PACK32:
    case VF::D32_SFLOAT:               return Depth;
    case VF::S8_UINT:                  return Stencil;
    case VF::D24_UNORM_S8_UINT:
    case VF::D32_SFLOAT_S8_UINT:       return DepthStencil;
    default:                           break;
    }

    const auto componentCount = getTextureComponentCount(format());
    const auto sampleType = getTextureSampleType(format());
    const auto integer = (sampleType == TextureSampleType::Int8
        || sampleType == TextureSampleType::Int16
        || sampleType == TextureSampleType::Int32
        || sampleType == TextureSampleType::Uint8
        || sampleType == TextureSampleType::Uint16
        || sampleType == TextureSampleType::Uint32);
    switch (componentCount) {
    case 1:  return (integer ? Red_Integer : Red);
    case 2:  return (integer ? RG_Integer : RG);
    case 3:  return (integer ? RGB_Integer : RGB);
    case 4:  return (integer ? RGBA_Integer : RGBA);
    default: return NoSourceFormat;
    }
}

uint32_t TextureData::pixelType() const
{
    if (isNull())
        return NoPixelType;
    if (mKtxTexture->classId == ktxTexture1_c)
        return asTexture1(mKtxTexture.get())->glType;
    if (isCompressed())
        return NoPixelType;

    using VF = VulkanFormat;
    const auto vkFormat =
        static_cast<VF>(asTexture2(mKtxTexture.get())->vkFormat);
    switch (vkFormat) {
    case VF::R4G4B4A4_UNORM_PACK16:    return UInt16_RGBA4;
    case VF::R5G6B5_UNORM_PACK16:      return UInt16_R5G6B5;
    case VF::A1R5G5B5_UNORM_PACK16:    return UInt16_RGB5A1_Rev;
    case VF::A2R10G10B10_UNORM_PACK32:
    case VF::A2B10G10R10_UNORM_PACK32: return UInt32_RGB10A2_Rev;
    case VF::B10G11R11_UFLOAT_PACK32:  return UInt32_RG11B10F;
    case VF::E5B9G9R9_UFLOAT_PACK32:   return UInt32_RGB9_E5;
    case VF::D16_UNORM:                return UInt16;
    case VF::X8_D24_UNORM_PACK32:      return UInt32;
    case VF::D32_SFLOAT:               return Float32;
    case VF::S8_UINT:                  return UInt8;
    case VF::D24_UNORM_S8_UINT:        return UInt32_D24S8;
    case VF::D32_SFLOAT_S8_UINT:       return Float32_D32_UInt32_S8_X24;
    default:                           break;
    }

    switch (getTextureDataType(format())) {
    case TextureDataType::Int8:       return Int8;
    case TextureDataType::Int16:      return Int16;
    case TextureDataType::Int32:      return Int32;
    case TextureDataType::Uint8:      return UInt8;
    case TextureDataType::Uint16:     return UInt16;
    case TextureDataType::Uint32:     return UInt32;
    case TextureDataType::Float16:    return Float16;
    case TextureDataType::Float32:    return Float32;
    case TextureDataType::Packed:
    case TextureDataType::Compressed: return NoPixelType;
    }
    return NoPixelType;
}

int TextureData::getLevelWidth(int level) const
{
    return (isNull()
            ? 0
            : std::max(static_cast<int>(mKtxTexture->baseWidth) >> level, 1));
}

int TextureData::getLevelHeight(int level) const
{
    return (isNull()
            ? 0
            : std::max(static_cast<int>(mKtxTexture->baseHeight) >> level, 1));
}

int TextureData::getLevelDepth(int level) const
{
    return (isNull()
            ? 0
            : std::max(static_cast<int>(mKtxTexture->baseDepth) >> level, 1));
}

int TextureData::getLevelStride(int level) const
{
    return (isNull()
            ? 0
            : static_cast<int>(ktxTexture_GetRowPitch(mKtxTexture.get(),
                  static_cast<ktx_uint32_t>(level))));
}

int TextureData::levels() const
{
    return (isNull() ? 0 : static_cast<int>(mKtxTexture->numLevels));
}

int TextureData::layers() const
{
    if (isNull())
        return 0;
    return static_cast<int>(mKtxTexture->numLayers);
}

int TextureData::faces() const
{
    return (isNull() ? 0 : static_cast<int>(mKtxTexture->numFaces));
}

uchar *TextureData::getWriteonlyData()
{
    return getWriteonlyData(0, 0, 0);
}

const uchar *TextureData::getData() const
{
    return getData(0, 0, 0);
}

int TextureData::getDataSize() const
{
    return static_cast<int>(ktxTexture_GetDataSize(mKtxTexture.get()));
}

uchar *TextureData::getWriteonlyData(int level, int layer, int face)
{
    if (isNull())
        return nullptr;

    const auto rowOrder = mRowOrder;
    if (mKtxTexture.use_count() > 1
        && !create(getTarget(), format(), width(), height(), depth(), layers(),
            levels()))
        return nullptr;
    mRowOrder = rowOrder;

    mPlainImage = false;
    return const_cast<uchar *>(
        static_cast<const TextureData *>(this)->getData(level, layer, face));
}

const uchar *TextureData::getData(int level, int layer, int faceSlice) const
{
    if (isNull())
        return nullptr;

    auto offset = ktx_size_t{ };
    if (ktxTexture_GetImageOffset(mKtxTexture.get(),
            static_cast<ktx_uint32_t>(level), static_cast<ktx_uint32_t>(layer),
            static_cast<ktx_uint32_t>(faceSlice), &offset)
        == KTX_SUCCESS)
        return ktxTexture_GetData(mKtxTexture.get()) + offset;

    return nullptr;
}

size_t TextureData::getOffset(int level, int layer, int faceSlice) const
{
    return std::distance(static_cast<const uchar *>(ktxTexture_GetData(
        mKtxTexture.get())), getData(level, layer, faceSlice));
}

int TextureData::getImageSize(int level) const
{
    if (isNull())
        return 0;
    return static_cast<int>(ktxTexture_GetImageSize(mKtxTexture.get(),
        static_cast<ktx_uint32_t>(level)));
}

int TextureData::getSlicesSize(int level) const
{
    return getImageSize(level) * getLevelDepth(level);
}

int TextureData::getLevelSize(int level) const
{
    if (isNull())
        return 0;
    return static_cast<int>(ktxTexture_GetLevelSize(mKtxTexture.get(),
        static_cast<ktx_uint32_t>(level)));
}

TextureData TextureData::withLevels(int count) const
{
    if (count == levels())
        return *this;
    auto copy = TextureData{};
    if (isNull() || !copy.create(getTarget(), format(), width(), height(),
            depth(), layers(), count))
        return {};
    copy.clear();
    for (auto i = 0; i < std::min(count, levels()); ++i) {
        if (copy.getImageSize(i) != getImageSize(i))
            return {};
        for (auto layer = 0; layer < layers(); ++layer)
            for (auto face = 0; face < getLevelDepth(i) * faces(); ++face)
                std::memcpy(copy.getWriteonlyData(i, layer, face),
                    getData(i, layer, face), static_cast<size_t>(getImageSize(i)));
    }
    copy.setRowOrder(rowOrder());
    return copy;
}

void TextureData::clear()
{
    if (!isNull()) {
        getWriteonlyData(0, 0, 0);
        std::memset(ktxTexture_GetData(mKtxTexture.get()), 0,
            static_cast<size_t>(getDataSize()));
    }
}

#if defined(OPENGL_ENABLED)
bool TextureData::uploadGL(GLuint *textureId) const
{
    if (isNull() || !textureId)
        return false;

    auto error = GLenum{ };
    auto target = static_cast<GLenum>(getTarget());
    const auto result =
        ktxTexture_GLUpload(mKtxTexture.get(), textureId, &target, &error);

    Q_ASSERT(glGetError() == GL_NO_ERROR);
    return (result == KTX_SUCCESS);
}
#endif // defined(OPENGL_ENABLED)

#if defined(VULKAN_ENABLED)
uint32_t TextureData::getVkFormat() const
{
    return (isNull()
            ? static_cast<uint32_t>(VK_FORMAT_UNDEFINED)
            : static_cast<uint32_t>(ktxTexture_GetVkFormat(mKtxTexture.get())));
}

bool TextureData::uploadVK(ktxVulkanDeviceInfo *vdi,
    ktxVulkanTexture *vkTexture, VkImageUsageFlags usageFlags,
    VkImageLayout finalLayout) const
{
    if (isNull() || !vkTexture || !vdi)
        return false;

    const auto texture = mKtxTexture.get();
    const auto result = ktxTexture_VkUploadEx(texture, vdi, vkTexture,
        VK_IMAGE_TILING_OPTIMAL, usageFlags, finalLayout);

    return (result == KTX_SUCCESS);
}
#endif // defined(VULKAN_ENABLED)
