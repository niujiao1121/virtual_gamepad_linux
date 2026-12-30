#pragma once
#include <filesystem>

struct SDL_Window;

namespace zoom_test {
void Setup();
std::filesystem::path Config();
void Tick(SDL_Window* window);
void Resized(SDL_Window* window);
void Drawn(SDL_Window* window);
bool Presented(SDL_Window* window);
int Result();
}
