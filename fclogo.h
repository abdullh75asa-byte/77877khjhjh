#pragma once

// Embedded brand logo: assest/fclogo.png (1438x1094 RGBA PNG).
// The raw PNG bytes live in fclogo_data.cpp so the exe needs no external file.
extern const unsigned char fclogo_png[];
extern const unsigned int  fclogo_png_len;

// Source aspect ratio (width / height) — used to draw the logo undistorted.
inline constexpr float FCLOGO_AR = 1438.f / 1094.f;
