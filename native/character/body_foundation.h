// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "humanoid.h"

namespace ftebroom::character {
inline double foundationTransition(double start,double end,double value) {
  const auto t=std::clamp((value-start)/(end-start),0.,1.);
  return t*t*(3.-2.*t);
}

inline Vec3 foundationVolume(const Vec3& reference,double ribWidth,double thighVolume,
                             double calfVolume) {
  const auto [x,y,z]=reference;
  const auto band=[y](double lo,double rise,double fall,double hi) {
    return foundationTransition(lo,rise,y)*(1.-foundationTransition(fall,hi,y));
  };
  const auto rib=band(9.3,10.65,12.6,13.57)*(1.-foundationTransition(1.15,1.88,std::abs(x)));
  const auto thigh=band(4.55,5.70,7.40,8.35)*thighVolume;
  const auto calf=band(1.45,2.27,3.35,4.18)*calfVolume;
  // Increase limb cross sections around their local axes without changing
  // the height or centre of the joint, or pushing on the opposite limb.
  const auto legCentre=std::copysign(.91,x);
  const auto leg=.11*thigh+.12*calf;
  return {.088*ribWidth*rib*x+leg*(x-legCentre),0.,leg*(z-.14)};
}

inline Vec3 foundationLegProportions(Vec3 point,double legRatio) {
  const auto y=point[1];
  const auto throughHip=foundationTransition(0.,8.3,y)*(1.-foundationTransition(8.3,14.1,y));
  point[1]+=.38*legRatio*throughHip;
  return point;
}

inline void readAdultMaleFoundation(Humanoid& rig,std::string_view bytes) {
  AssetReader reader(bytes);
  if (reader.read(4)!="RBA1" || reader.word()!=1 || reader.read(64)!=rig.rigHash)
    throw std::runtime_error("The adult body shape belongs to another rig");
  const auto count=reader.word();
  if (count==0 || count>65536 || reader.remaining()!=std::size_t(count)*12 ||
      std::any_of(rig.vertices.begin(),rig.vertices.end(),[count](const auto& v) {return v.source>=count;}))
    throw std::runtime_error("Invalid adult body shape dimensions");
  auto offsets=std::make_shared<std::vector<Vec3>>();
  offsets->reserve(count);
  for (unsigned i=0;i<count;++i)
    offsets->push_back({reader.scalar(.6),reader.scalar(.6),reader.scalar(.6)});
  rig.adultMaleFoundation=std::move(offsets);
}
} // namespace ftebroom::character
