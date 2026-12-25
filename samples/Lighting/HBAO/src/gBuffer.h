#pragma once

#include <glad/glad.h>
#include <iostream>

struct HBAOGBuffer
{
    GLuint framebuffer = 0, position = 0, normal = 0, faceNormal = 0, depth = 0;
    GLuint halfFBO = 0, halfAO = 0;
    GLuint aoFBO = 0, ao = 0, blurFBO = 0, blurredAO = 0;
    GLuint depthFBO = 0, tiledDepth = 0, tiledFBO = 0, tiledAO = 0;
    int atlasWidth = 0, atlasHeight = 0;

    bool initialize(int width, int height)
    {
        release();
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        depth = texture(width, height, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT);
        position = texture(width, height, GL_RGB32F, GL_RGB, GL_FLOAT);
        normal = texture(width, height, GL_RGB16F, GL_RGB, GL_FLOAT);
        faceNormal = texture(width, height, GL_RGB16F, GL_RGB, GL_FLOAT);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, position, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, normal, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D, faceNormal, 0);
        const GLenum attachments[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2};
        glDrawBuffers(3, attachments);

        // Round up so all 16 tiles have the same size, even after an odd-sized resize.
        atlasWidth = ((width + 3) / 4) * 4;
        atlasHeight = ((height + 3) / 4) * 4;
        const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE
            && createTarget(halfFBO, halfAO, (width + 1) / 2, (height + 1) / 2, GL_R16F, GL_RED)
            && createTarget(aoFBO, ao, width, height, GL_R16F, GL_RED)
            && createTarget(blurFBO, blurredAO, width, height, GL_R16F, GL_RED)
            && createTarget(depthFBO, tiledDepth, atlasWidth, atlasHeight, GL_R32F, GL_RED)
            && createTarget(tiledFBO, tiledAO, atlasWidth, atlasHeight, GL_R16F, GL_RED);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!complete)
            std::cout << "HBAO framebuffer is incomplete" << std::endl;
        return complete;
    }

    void release()
    {
        const GLuint textures[] = {position, normal, faceNormal, depth, halfAO, ao, blurredAO, tiledDepth, tiledAO};
        const GLuint buffers[] = {framebuffer, halfFBO, aoFBO, blurFBO, depthFBO, tiledFBO};
        glDeleteTextures(9, textures);
        glDeleteFramebuffers(6, buffers);
        *this = HBAOGBuffer{};
    }

private:
    static bool createTarget(GLuint& fbo, GLuint& color, int width, int height, GLint internalFormat, GLenum format)
    {
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        color = texture(width, height, internalFormat, format, GL_FLOAT);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }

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
