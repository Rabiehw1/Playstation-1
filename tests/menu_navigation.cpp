// Windows menu smoke test. Link Scarab's ImGui, menu, settings, scarab.rc,
// windowscodecs and ole32 to test the same embedded PNG as the application.
#include "menu.h"
#include "imgui.h"
#include <cassert>
#include <cstdio>
using namespace scarab;
int main() {
    Settings settings;
    for (const char* p: {"Display", "Audio", "Controllers", "Emulation", "Memory cards", "PGXP"}) {
        Setting s;
        s.section="Test";
        s.page=s.key=s.label=p;
        s.kind=Kind::Bool;
        s.fallback="false";
        settings.define(s);
    }
    int artworkUploads = 0;
    GameMenu menu;
    menu.init("", [&](const unsigned char* pixels, int width, int height) {
        if (width == 1344 && height == 756) {
            assert(pixels);
            ++artworkUploads;
            return uintptr_t(2);
        }
        return uintptr_t(1);
    }, [](uintptr_t){});
    menu.set_settings(&settings,[](const Setting&){});
    MenuState state;
    for(int width:{640,960,1600,3840}) {
        auto press=[&](bool MenuKeys::*key) {
            MenuKeys in{};
            if(key) in.*key=true;
            auto result=menu.update(in,state,width,width*3/5,1.f/60);
            assert(menu.draw_data());
            return result;
        };
        menu.open();
        press(nullptr);
        assert(artworkUploads == 1);
        bool drewArtwork = false;
        for (const ImDrawList* list : menu.draw_data()->CmdLists)
            for (const auto& cmd : list->CmdBuffer)
                if (cmd.GetTexID() == ImTextureID(2)) drewArtwork = true;
        assert(drewArtwork);
        press(&MenuKeys::down);
        assert(press(&MenuKeys::accept)==MenuAction::SaveState);
        press(&MenuKeys::down);
        assert(press(&MenuKeys::accept)==MenuAction::None);
        press(&MenuKeys::cancel);
        press(&MenuKeys::down);
        assert(press(&MenuKeys::accept)==MenuAction::None);
        press(nullptr);
        for(int i=0;i<5;++i) {
            press(&MenuKeys::page_next);
            press(nullptr);
            if(i<4) press(&MenuKeys::accept);
        }
        for(int j=0;j<6;++j) press(&MenuKeys::up);
        press(&MenuKeys::down);press(&MenuKeys::down);
        assert(press(&MenuKeys::accept)==MenuAction::None);
        assert(press(&MenuKeys::accept)==MenuAction::None);
        press(&MenuKeys::cancel);
        press(&MenuKeys::down);
        assert(press(&MenuKeys::accept)==MenuAction::Quit);
        menu.close();
        std::fprintf(stderr,"%d passed\n",width);
    }
}
