#pragma once

#include <glad/glad.h>
#include <iostream>

enum class SSAOImplementation
{
    LearnOpenGL,
    OGLDevPosition,
    OGLDevDepth,
    Count
};

// Recreate only the attachments used by the selected implementation. The depth
// reconstruction path stores no position, normal, or albedo color textures.
struct SSAOGBuffer
{
    GLuint framebuffer = 0;
    GLuint position = 0, normal = 0, albedo = 0, depth = 0;

    bool initialize(int width, int height, SSAOImplementation implementation)
    {
        release();
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        // create and attach depth buffer (texture, so SSAO can sample it)
        depth = texture(width, height, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);

        if (implementation == SSAOImplementation::OGLDevDepth)
        {
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
        }
        else
        {
            // position color buffer
            // floating point, positions aren't clamped to [0.0, 1.0]
            position = texture(width, height, GL_RGB32F, GL_RGB, GL_FLOAT);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, position, 0);
            if (implementation == SSAOImplementation::LearnOpenGL)
            {
                // normal color buffer
                normal = texture(width, height, GL_RGB16F, GL_RGB, GL_FLOAT);
                // color buffer
                albedo = texture(width, height, GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, normal, 0);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D, albedo, 0);
                // tell OpenGL which color attachments we'll use (of this framebuffer) for rendering
                const GLenum attachments[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2};
                glDrawBuffers(3, attachments);
            }
            else
                glDrawBuffer(GL_COLOR_ATTACHMENT0);
        }

        // finally check if framebuffer is complete
        const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!complete)
            std::cerr << "SSAO geometry framebuffer is incomplete" << std::endl;
        return complete;
    }

    void release()
    {
        const GLuint textures[] = {position, normal, albedo, depth};
        glDeleteTextures(4, textures);
        glDeleteFramebuffers(1, &framebuffer);
        framebuffer = position = normal = albedo = depth = 0;
    }

private:
    static GLuint texture(int width, int height, GLint internalFormat, GLenum format, GLenum type)
    {
        GLuint result;
        glGenTextures(1, &result);
        glBindTexture(GL_TEXTURE_2D, result);
        glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, format, type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        // ensure not accidentally oversample position/depth values in
        // screen-space outside the texture's default coordinate region
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return result;
    }
};
