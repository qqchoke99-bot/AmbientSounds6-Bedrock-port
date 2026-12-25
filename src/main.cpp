#include "as6/Runtime.hpp"

#include <pl/Mod.hpp>

class AmbientSoundsMod {
public:
    bool load(pl::mod::ModContext& context) {
        return as6::Runtime::get().load(context);
    }

    bool enable(pl::mod::ModContext& context) {
        return as6::Runtime::get().enable(context);
    }

    bool disable(pl::mod::ModContext& context) {
        return as6::Runtime::get().disable(context);
    }

    bool unload(pl::mod::ModContext& context) {
        return as6::Runtime::get().unload(context);
    }
};

PL_REGISTER_MOD(AmbientSoundsMod, AmbientSoundsMod{})
