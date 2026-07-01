#pragma once
#include <windows.h>
#include <GL/gl.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

struct GLTexture {
    GLuint id = 0;
    int width = 0;
    int height = 0;

    void create(int w, int h) {
        if (id == 0) glGenTextures(1, &id);
        width = w;
        height = h;
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    }

    void update(const cv::Mat& image) {
        if (image.empty()) return;
        cv::Mat rgb;
        if (image.channels() == 1) {
            cv::cvtColor(image, rgb, cv::COLOR_GRAY2RGB);
        } else if (image.channels() == 3) {
            cv::cvtColor(image, rgb, cv::COLOR_BGR2RGB);
        } else if (image.channels() == 4) {
            cv::cvtColor(image, rgb, cv::COLOR_BGRA2RGB);
        } else {
            rgb = image;
        }

        if (rgb.cols != width || rgb.rows != height) {
            create(rgb.cols, rgb.rows);
        }

        glBindTexture(GL_TEXTURE_2D, id);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, rgb.cols, rgb.rows,
                        GL_RGB, GL_UNSIGNED_BYTE, rgb.data);
    }

    void destroy() {
        if (id != 0) {
            glDeleteTextures(1, &id);
            id = 0;
        }
    }
};
