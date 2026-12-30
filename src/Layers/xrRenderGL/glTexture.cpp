// Texture.cpp: implementation of the CTexture class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include <gli/gli.hpp>

namespace xray::render::RENDER_NAMESPACE
{
#ifdef XR_PLATFORM_ANDROID
static gli::texture LoadDDS(const void* data, size_t size)
{
    using namespace gli::detail;
    constexpr size_t headerSize = sizeof(FOURCC_DDS) + sizeof(dds_header);
    if (size <= headerSize || memcmp(data, FOURCC_DDS, sizeof(FOURCC_DDS)) != 0)
        return {};

    const auto* bytes = static_cast<const char*>(data);
    dds_header header;
    memcpy(&header, bytes + sizeof(FOURCC_DDS), sizeof(header));
    if (!header.Width || !header.Height || header.Size != sizeof(header))
        return {};

    if ((header.Format.fourCC == gli::dx::D3DFMT_DX10 || header.Format.fourCC == gli::dx::D3DFMT_GLI1) &&
        size <= headerSize + sizeof(dds_header10))
        return {};

    // Some original textures set the mipmap flag with a zero level count.
    if ((header.Flags & DDSD_MIPMAPCOUNT) && !header.MipMapLevels)
    {
        header.MipMapLevels = 1;
        xr_vector<char> copy(bytes, bytes + size);
        memcpy(copy.data() + sizeof(FOURCC_DDS), &header, sizeof(header));
        return gli::load_dds(copy.data(), size);
    }
    return gli::load_dds(bytes, size);
}

template <typename Block>
static void DecodeBlocks(xr_vector<u32>& pixels, const void* data, u32 width, u32 height,
    gli::detail::texel_block4x4 (*decode)(const Block&))
{
    const auto* src = static_cast<const u8*>(data);
    pixels.resize(size_t(width) * height);
    for (u32 y = 0; y < height; y += 4)
    {
        for (u32 x = 0; x < width; x += 4)
        {
            Block block;
            memcpy(&block, src, sizeof(block));
            src += sizeof(block);
            const auto rgba = decode(block);
            for (u32 row = 0; row < 4 && y + row < height; ++row)
            {
                for (u32 col = 0; col < 4 && x + col < width; ++col)
                    pixels[(y + row) * width + x + col] = glm::packUnorm4x8(rgba.Texel[row][col]);
            }
        }
    }
}
#endif

void fix_texture_name(pstr fn)
{
    pstr _ext = strext(fn);
    if (_ext &&
        (0 == xr_stricmp(_ext, ".tga") ||
            0 == xr_stricmp(_ext, ".dds") ||
            0 == xr_stricmp(_ext, ".bmp") ||
            0 == xr_stricmp(_ext, ".ogm")))
        *_ext = 0;
}

int get_texture_load_lod(LPCSTR fn)
{
    CInifile::Sect& sect = pSettings->r_section("reduce_lod_texture_list");

    for (const auto& item : sect.Data)
    {
        if (strstr(fn, item.first.c_str()))
        {
            if (psTextureLOD < 1)
                return 0;
            if (psTextureLOD < 3)
                return 1;
            return 2;
        }
    }

    if (psTextureLOD < 2)
        return 0;
    if (psTextureLOD < 4)
        return 1;
    return 2;
}

u32 calc_texture_size(int lod, u32 mip_cnt, size_t orig_size)
{
    if (1 == mip_cnt)
        return orig_size;

    int _lod = lod;
    float res = float(orig_size);

    while (_lod > 0)
    {
        --_lod;
        res -= res / 1.333f;
    }
    return iFloor(res);
}

GLuint CRender::texture_load(pcstr fRName, u32& ret_msize, GLenum& ret_desc, u32& ret_width, u32& ret_height)
{
    ret_msize = 0;
    R_ASSERT1_CURE(fRName && fRName[0], { return 0; });

    GLuint pTexture = 0;
    string_path fn;
    {
        // make file name
        string_path fname;
        xr_strcpy(fname, fRName);
        fix_texture_name(fname);

        // Call to FS.exist WRITES to fn !

        if (!FS.exist(fn, "$game_textures$", fname, ".dds") && strstr(fname, "_bump"))
        {
            Msg("! Fallback to default bump map: %s", fname);
            if (strstr(fname, "_bump#"))
                R_ASSERT1_CURE(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump#", ".dds"), return 0);
            else
                R_ASSERT1_CURE(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump", ".dds"), return 0);
        }
        else
        {
            bool exist = false;

            for (cpcstr folder : { "$level$", "$game_saves$", "$game_textures$" })
            {
                exist = FS.exist(fn, folder, fname, ".dds");
                if (exist)
                    break;
            }

            if (!exist)
            {
                Msg("! Can't find texture '%s'", fname);
                if (!FS.exist(fn, "$game_textures$", "ed\\ed_not_existing_texture", ".dds"))
                    return 0;
            }
        }
    }

    // Load and get header
    IReader* S = FS.r_open(fn);
    R_ASSERT2_CURE(S, fn, { return 0; });
    size_t img_size = S->length();
#ifdef DEBUG
    Msg("* Loaded: %s[%d]b", fn, img_size);
#endif // DEBUG
#ifdef XR_PLATFORM_ANDROID
    gli::texture texture = LoadDDS(S->pointer(), img_size);
#else
    gli::texture texture = gli::load((char*)S->pointer(), img_size);
#endif
    FS.r_close(S);
    if (texture.empty())
    {
        Msg("! Invalid texture: %s", fn);
        return 0;
    }

    const u32 mip_cnt = static_cast<u32>(texture.levels());

#ifdef XR_OPENGL_ES
    gli::gl GL(gli::gl::PROFILE_ES30);
#else
    gli::gl GL(gli::gl::PROFILE_GL33);
#endif

    gli::gl::format const format = GL.translate(texture.format(), texture.swizzles());
    GLenum target = GL.translate(texture.target());
    GLenum internal = format.Internal;
#ifdef XR_PLATFORM_ANDROID
    const auto source = texture.format();
    if (source == gli::FORMAT_BGR8_UNORM_PACK32 || source == gli::FORMAT_BGR8_SRGB_PACK32)
        internal = gli::is_srgb(source) ? GL_SRGB8_ALPHA8 : GL_RGBA8;
    const bool dxt = source >= gli::FORMAT_RGB_DXT1_UNORM_BLOCK8 && source <= gli::FORMAT_RGBA_DXT5_SRGB_BLOCK16;
    const bool nativeDxt = gli::is_srgb(source) ? GLAD_GL_EXT_texture_compression_s3tc_srgb :
        source <= gli::FORMAT_RGBA_DXT1_SRGB_BLOCK8 ? HW.Dxt1 :
        source <= gli::FORMAT_RGBA_DXT3_SRGB_BLOCK16 ? HW.Dxt3 : HW.Dxt5;
    const bool decode = dxt && !nativeDxt && (target == GL_TEXTURE_2D || target == GL_TEXTURE_CUBE_MAP);
    xr_vector<u32> pixels;
    if (decode)
        internal = gli::is_srgb(source) ? GL_SRGB8_ALPHA8 : GL_RGBA8;
#endif

    const texture_upload_unit uploadUnit(target);
    glGenTextures(1, &pTexture);
    glBindTexture(target, pTexture);

    glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(texture.levels() - 1));

#ifdef XR_PLATFORM_ANDROID
    constexpr GLenum channels[] = { GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA };
    for (int i = 0; i < 4; ++i)
    {
        if (format.Swizzles[i] != channels[i])
            glTexParameteri(target, GL_TEXTURE_SWIZZLE_R + i, format.Swizzles[i]);
    }
    const bool packedRows = gli::block_size(source) % 4 != 0;
    if (packedRows)
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const auto texels = [&](size_t layer, size_t face, size_t level) { return texture.data(layer, face, level); };
#elif defined(XR_PLATFORM_WEB)
    const bool swapRedBlue = !gli::is_compressed(texture.format()) && gli::block_size(texture.format()) == 4
        && format.Swizzles[gli::SWIZZLE_RED] == GL_BLUE;
    xr_vector<u8> reordered;
    const auto texels = [&](size_t layer, size_t face, size_t level) -> const void*
    {
        const void* data = texture.data(layer, face, level);
        if (!swapRedBlue)
            return data;
        const size_t size = texture.size(level);
        reordered.assign(static_cast<const u8*>(data), static_cast<const u8*>(data) + size);
        for (size_t i = 0; i + 3 < size; i += 4)
            std::swap(reordered[i], reordered[i + 2]);
        return reordered.data();
    };
#else
    if (gli::gl::EXTERNAL_RED != format.External) // skip for proper greyscale-alpha font textures
        glTexParameteriv(target, GL_TEXTURE_SWIZZLE_RGBA, &format.Swizzles[gli::SWIZZLE_RED]);
    const auto texels = [&](size_t layer, size_t face, size_t level) { return texture.data(layer, face, level); };
#endif

    glm::tvec3<GLsizei> const tex_extent(texture.extent());

    GLenum err;
    switch (texture.target())
    {
    case gli::TARGET_2D:
    case gli::TARGET_CUBE:
        glTexStorage2D(target, static_cast<GLint>(texture.levels()), internal,
                       tex_extent.x, tex_extent.y);
        err = glGetError();
        if (err != GL_NO_ERROR)
        {
            VERIFY(err == GL_NO_ERROR);
            Msg("! OpenGL: 0x%x: Invalid 2D texture: '%s'", err, fn);
        }
        break;
    case gli::TARGET_3D:
    case gli::TARGET_CUBE_ARRAY:
        glTexStorage3D(target, static_cast<GLint>(texture.levels()), internal,
                       tex_extent.x, tex_extent.y, tex_extent.z);
        err = glGetError();
        if (err != GL_NO_ERROR)
        {
            VERIFY(err == GL_NO_ERROR);
            Msg("! OpenGL: 0x%x: Invalid 3D texture: '%s'", err, fn);
        }
        break;
    default:
        NODEFAULT;
        break;
    }

    for (size_t layer = 0; layer < texture.layers(); ++layer)
    {
        for (size_t face = 0; face < texture.faces(); ++face)
        {
            for (size_t level = 0; level < texture.levels(); ++level)
            {
                glm::tvec3<GLsizei> const tex_level_extent(texture.extent(level));
                GLenum sub_target = gli::is_target_cube(texture.target())
                         ? static_cast<GLenum>(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face)
                         : target;

                switch (texture.target())
                {
                case gli::TARGET_2D:
                case gli::TARGET_CUBE:
                {
#ifdef XR_PLATFORM_ANDROID
                    if (decode)
                    {
                        const auto width = tex_level_extent.x;
                        const auto height = tex_level_extent.y;
                        const void* data = texture.data(layer, face, level);
                        if (source <= gli::FORMAT_RGBA_DXT1_SRGB_BLOCK8)
                            DecodeBlocks(pixels, data, width, height, gli::detail::decompress_dxt1_block);
                        else if (source <= gli::FORMAT_RGBA_DXT3_SRGB_BLOCK16)
                            DecodeBlocks(pixels, data, width, height, gli::detail::decompress_dxt3_block);
                        else
                            DecodeBlocks(pixels, data, width, height, gli::detail::decompress_dxt5_block);
                        CHK_GL(glTexSubImage2D(sub_target, GLint(level), 0, 0, width, height, GL_RGBA,
                            GL_UNSIGNED_BYTE, pixels.data()));
                        break;
                    }
#endif
                    if (gli::is_compressed(texture.format()))
                    {
                        glCompressedTexSubImage2D(sub_target, static_cast<GLint>(level),
                                    0, 0, tex_level_extent.x, tex_level_extent.y,
                                    format.Internal, static_cast<GLsizei>(texture.size(level)),
                                    texture.data(layer, face, level));
                        err = glGetError();
                        if (err != GL_NO_ERROR)
                        {
                            VERIFY(err == GL_NO_ERROR);
                            Msg("! OpenGL: 0x%x: Invalid 2D compressed subtexture: '%s'", err, fn);
                        }
                    }
                    else
                    {
                        glTexSubImage2D(sub_target, static_cast<GLint>(level),
                                    0, 0, tex_level_extent.x, tex_level_extent.y,
                                    format.External, format.Type,
                                    texels(layer, face, level));
                        err = glGetError();
                        if (err != GL_NO_ERROR)
                        {
                            VERIFY(err == GL_NO_ERROR);
                            Msg("! OpenGL: 0x%x: Invalid 2D subtexture: '%s'", err, fn);
                        }

                    }
                    break;
                }
                case gli::TARGET_3D:
                case gli::TARGET_CUBE_ARRAY:
                {
                    if (gli::is_compressed(texture.format()))
                    {
                        glCompressedTexSubImage3D(target, static_cast<GLint>(level),
                                    0, 0, 0, tex_level_extent.x, tex_level_extent.y, tex_level_extent.z,
                                    format.Internal, static_cast<GLsizei>(texture.size(level)),
                                    texture.data(layer, face, level));
                        err = glGetError();
                        if (err != GL_NO_ERROR)
                        {
                            VERIFY(err == GL_NO_ERROR);
                            Msg("! OpenGL: 0x%x: Invalid compressed 3D subtexture: '%s'", err, fn);
                        }
                    }
                    else
                    {
                        glTexSubImage3D(target, static_cast<GLint>(level),
                                    0, 0, 0, tex_level_extent.x, tex_level_extent.y, tex_level_extent.z,
                                    format.External, format.Type,
                                    texels(layer, face, level));
                        err = glGetError();
                        if (err != GL_NO_ERROR)
                        {
                            VERIFY(err == GL_NO_ERROR);
                            Msg("! OpenGL: 0x%x: Invalid 3D subtexture: '%s'", err, fn);
                        }
                    }
                    break;
                }
                default:
                    NODEFAULT;
                    break;
                }
            }
        }
    }

#ifdef XR_PLATFORM_ANDROID
    if (packedRows)
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
#endif
    xr_strlwr(fn);
    ret_desc = target;
    ret_width = tex_extent.x;
    ret_height = tex_extent.y;
    int img_loaded_lod = is_target_cube(texture.target()) ? 0 : get_texture_load_lod(fn);
    ret_msize = calc_texture_size(img_loaded_lod, mip_cnt, img_size);
    return pTexture;
}
} // namespace xray::render::RENDER_NAMESPACE
