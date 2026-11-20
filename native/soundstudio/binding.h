// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "wave.h"

namespace ftebroom::soundstudio {
struct GameSoundBinding {
  std::string_view profile, entity, key, explanation;
  bool includeRoot=false;
};
inline constexpr GameSoundBinding gameBindings[]={
  {"q1.conservative","","","Precache and play the sound from your mod's QuakeC."},
  {"q1.retro","","","Precache and play the sound from your mod's QuakeC."},
  {"q2.classic","target_speaker","noise","Attach to an existing Quake II target_speaker."},
  {"q3.classic","target_speaker","noise","Attach to an existing Quake III target_speaker.",true},
  {"hl.goldsrc","ambient_generic","message","Attach to an existing Half-Life ambient_generic."},
  {"fte.baked","","","Use the baked WAV in your FTE mod's sound event or gamecode."},
  {"author.wav","","","Use a game profile for an entity binding."}
};
inline const GameSoundBinding& gameBinding(std::string_view profileId) {
  for (auto& binding:gameBindings) if (binding.profile==profileId) return binding;
  throw Error(ErrorCode::Schema,"Unsupported game binding profile.");
}
inline std::string bindingPath(const GameSoundBinding& binding,std::string_view runtimePath) {
  require(runtimePath.size()<64 && runtimePath.substr(0,9)=="sound/rb/" &&
          runtimePath.substr(runtimePath.size()-4)==".wav" && restrictedUri(runtimePath) &&
          std::all_of(runtimePath.begin(),runtimePath.end(),[](char c) {
            return c=='/' || c=='.' || c=='_' || c=='-' || (c>='0' && c<='9') || (c>='a' && c<='z');
          }),"Invalid generated sound path.");
  return std::string(binding.includeRoot?runtimePath:runtimePath.substr(6));
}
} // namespace ftebroom::soundstudio
