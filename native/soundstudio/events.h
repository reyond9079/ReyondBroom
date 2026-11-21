// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "binding.h"

namespace ftebroom::soundstudio {
struct SoundEvent {
  std::string id, sound;
  int frame=0;
  double gainDb=0, pitchSemitones=0;
};
struct EventTrack {
  std::string model, clip;
  int frames=1, rate=30;
  std::vector<SoundEvent> cues;
};
inline void validateEvents(const EventTrack& track) {
  require(restrictedUri(track.model) &&
    (track.model.rfind("models/",0)==0 || track.model.rfind("progs/",0)==0) &&
    !track.clip.empty() && track.clip.size()<=96 && track.frames>=1 && track.frames<=24000 &&
    track.rate>=1 && track.rate<=240 && !track.cues.empty() && track.cues.size()<=256,
    "Invalid model animation event track.");
  std::set<std::string> ids;
  for (const auto& cue:track.cues) {
    require(identifier(cue.id) && ids.insert(cue.id).second && cue.frame>=0 && cue.frame<track.frames &&
      inRange(cue.gainDb,-60,6) && inRange(cue.pitchSemitones,-24,24),"Invalid or duplicate animation event.");
    bindingPath(gameBinding("q3.classic"),cue.sound);
  }
}
inline Json writeEvents(const EventTrack& track) {
  validateEvents(track);
  Json events=Json::array();
  for (const auto& cue:track.cues)
    events.push_back({{"id",cue.id},{"frame",cue.frame},{"timeSeconds",double(cue.frame)/track.rate},
      {"sound",cue.sound},{"gainDb",cue.gainDb},{"pitchSemitones",cue.pitchSemitones},{"variantPolicy","fixed"}});
  return {{"kind","reyondbroom-animation-sound-events"},{"schemaVersion",1},{"model",track.model},
    {"clip",track.clip},{"durationFrames",track.frames},{"framesPerSecond",track.rate},{"events",events}};
}
inline EventTrack readEvents(const Json& j) {
  try {
    require(j.at("kind")=="reyondbroom-animation-sound-events" && j.at("schemaVersion")==1,
      "Unsupported animation event manifest.");
    EventTrack result{j.at("model").get<std::string>(),j.at("clip").get<std::string>(),
      integer(j,"durationFrames",0,1,24000),integer(j,"framesPerSecond",0,1,240),{}};
    for (const auto& event:list(j,"events",256)) {
      const int frame=integer(event,"frame",-1,0,result.frames-1);
      const auto seconds=event.at("timeSeconds").get<double>();
      require(frame>=0 && inRange(seconds,0,24000) && std::abs(seconds-double(frame)/result.rate)<1e-7 &&
        event.value("variantPolicy","fixed")=="fixed","Invalid frame mapping or variant policy.");
      result.cues.push_back({event.at("id").get<std::string>(),event.at("sound").get<std::string>(),
        frame,event.value("gainDb",0.),event.value("pitchSemitones",0.)});
    }
    validateEvents(result);
    return result;
  } catch (const Json::exception& e) { throw Error(ErrorCode::Schema,e.what()); }
}
inline std::vector<SoundEvent> eventsCrossed(const EventTrack& track,int previous,int next,bool playing,bool wrapped) {
  std::vector<SoundEvent> result;
  if (!playing || (!wrapped && next<=previous)) return result;
  for (const auto& event:track.cues)
    if (wrapped?(event.frame>previous || event.frame<=next):(event.frame>previous && event.frame<=next))
      result.push_back(event);
  std::stable_sort(result.begin(),result.end(),[&](const auto& a,const auto& b) {
    return a.frame+(wrapped && a.frame<=next?track.frames:0)<
           b.frame+(wrapped && b.frame<=next?track.frames:0);
  });
  return result;
}
inline std::vector<SoundEvent> eventsDuringPlayback(const EventTrack& track, double before,
                                                  double advanced, double period) {
  if (!std::isfinite(before) || !std::isfinite(advanced) || !std::isfinite(period) ||
      period<=0 || before<0 || before>=period || advanced<=before) return {};
  const auto frame=[&](double seconds) {
    return std::min(track.frames-1,int(seconds/period*track.frames));
  };
  if (advanced-before>=period) return eventsCrossed(track,-1,track.frames-1,true,false);
  return eventsCrossed(track,frame(before),frame(std::fmod(advanced,period)),true,advanced>=period);
}
} // namespace ftebroom::soundstudio
