#pragma once

// Shared by the character list and the in-world 18-byte appearance.
// The low five bits of byte 16 still belong to wings and Fenrir.
namespace CompanionPet {
    constexpr int CampoFlicker = 200; // group 13, helper slot 8
    constexpr unsigned char FlickerAppearance = 0xC0;
    enum class Scene { CharacterList, World };

    template<class Byte>
    inline void SetFlicker(Byte (&appearance)[18], Scene scene) {
        appearance[5] &= 0xFC;
        // As with Panda, only the in-world path sets the extra helper bit.
        if (scene == Scene::World) appearance[10] |= 1;
        appearance[16] = static_cast<Byte>((appearance[16] & 0x1F) | FlickerAppearance);
    }
}
