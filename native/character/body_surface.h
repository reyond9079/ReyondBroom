// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "humanoid.h"

namespace ftebroom::character {
struct MaleBodySurface {
  struct Point {
    Vertex vertex{};
    std::array<unsigned,4> anchors{};
    std::array<double,4> blend{};
  };
  std::vector<Point> points;
  std::vector<Triangle> triangles;
  std::vector<Vec3> jointOffsets;
};

inline void readMaleBodySurface(Humanoid& rig,std::string_view bytes) {
  AssetReader reader(bytes);
  if (reader.read(4)!="RBT1" || reader.word()!=1 || reader.read(64)!=rig.rigHash)
    throw std::runtime_error("The replacement body mesh belongs to another rig");
  const auto vertices=reader.word(), triangles=reader.word(), joints=reader.word();
  if (!vertices || vertices>30000 || !triangles || triangles>60000 || joints!=rig.joints.size() ||
      reader.remaining()!=88u*vertices+12u*(triangles+joints))
    throw std::runtime_error("Invalid replacement body dimensions");
  auto surface=std::make_shared<MaleBodySurface>();
  surface->points.resize(vertices);
  surface->triangles.resize(triangles);
  surface->jointOffsets.resize(joints);
  const auto index=[&](unsigned count) {
    const auto value=reader.word();
    if (value>=count) throw std::runtime_error("Replacement body index outside its asset");
    return value;
  };
  const auto readBlend=[&](auto& values) {
    double sum=0.;
    for (auto& value : values) {
      value=reader.scalar(1.);
      if (value<0.) throw std::runtime_error("Invalid replacement body blend");
      sum+=value;
    }
    if (std::abs(sum-1.)>1e-5) throw std::runtime_error("Unnormalized replacement body blend");
    for (auto& value : values) value/=sum;
  };
  for (auto& point : surface->points) {
    auto& vertex=point.vertex;
    // The new mesh owns its weld IDs. Legacy skin, eyes and wardrobe keep theirs.
    vertex.source=65536+index(vertices);
    for (auto& id : point.anchors) id=index(unsigned(rig.vertices.size()));
    readBlend(point.blend);
    for (auto& coordinate : vertex.position) coordinate=reader.scalar(3.);
    for (auto& coordinate : vertex.uv) coordinate=reader.scalar(2.);
    for (auto& joint : vertex.joints) joint=std::uint8_t(index(joints));
    readBlend(vertex.weights);
  }
  for (auto& face : surface->triangles) {
    face.material=0;
    for (auto& id : face.indices) id=index(vertices);
  }
  for (auto& offset : surface->jointOffsets)
    for (auto& coordinate : offset) coordinate=reader.scalar(1.5);
  rig.adultMaleSurface=std::move(surface);
}

template<typename IsCovered>
inline void replaceMaleBodySurface(Humanoid& model,const MaleBodySurface& surface,
                                   const IsCovered& covered) {
  const auto first=std::uint32_t(model.vertices.size());
  model.vertices.reserve(first+surface.points.size());
  std::vector<bool> hidden;
  hidden.reserve(surface.points.size());
  for (const auto& point : surface.points) {
    auto vertex=point.vertex;
    vertex.color={};
    double coveredWeight=0.;
    for (std::size_t i=0;i<point.anchors.size();++i) {
      const auto source=point.anchors[i];
      const auto& anchor=model.vertices[source];
      const auto weight=point.blend[i];
      vertex.position=add(vertex.position,mul(anchor.position,weight));
      vertex.color=add(vertex.color,mul(anchor.color,weight));
      vertex.lipMask+=weight*anchor.lipMask;
      vertex.scalpMask+=weight*anchor.scalpMask;
      if (covered(source)) coveredWeight+=weight;
    }
    hidden.push_back(coveredWeight>.55);
    model.vertices.push_back(vertex);
  }
  model.triangles.erase(std::remove_if(model.triangles.begin(),model.triangles.end(),
      [](const auto& face) { return face.material==0; }),model.triangles.end());
  for (auto face : surface.triangles) {
    if (std::all_of(face.indices.begin(),face.indices.end(),[&](auto id) {return hidden[id];})) continue;
    for (auto& id : face.indices) id+=first;
    model.triangles.push_back(face);
  }
}

inline void recordFootSupport(Humanoid& model) {
  constexpr double angles[]{-40.,-32.,-24.,-16.,-8.,0.,8.,16.,24.,32.,40.};
  std::array<Mat4,std::size(angles)> pitch;
  for (std::size_t i=0;i<pitch.size();++i) pitch[i]=bb::rotation({angles[i],0.,0.});
  for (unsigned side=0;side<2;++side) {
    const auto bone=[&](std::string_view name) {
      return std::size_t(std::find_if(model.joints.begin(),model.joints.end(),
            [name](const auto& joint) {return joint.name==name;})-model.joints.begin());
    };
    const auto ankle=bone(side ? "foot.R" : "foot.L");
    const auto toe=bone(side ? "toe1-1.R" : "toe1-1.L");
    auto& support=model.footSupport[side];
    support.points.clear();
    if (ankle==model.joints.size() || toe==model.joints.size()) continue;
    const auto& pivot=model.joints[ankle].bindPosition;
    std::array<double,std::size(angles)> minima;
    minima.fill(1e9);
    std::array<Vec3,std::size(angles)> extrema{};
    for (const auto& vertex:model.vertices) {
      if (vertex.position[1]>pivot[1]) continue;
      double planted=0.;
      for (unsigned i=0;i<vertex.joints.size();++i)
        if (vertex.joints[i]==ankle || vertex.joints[i]==toe) planted+=vertex.weights[i];
      if (planted<.72) continue;
      const auto relative=sub(vertex.position,pivot);
      for (std::size_t i=0;i<pitch.size();++i) {
        const auto y=pitch[i].vector(relative)[1];
        if (y<minima[i]) {
          minima[i]=y;
          extrema[i]=relative;
        }
      }
    }
    if (minima[5]==1e9) continue;
    support.floor=pivot[1]+minima[5];
    for (const auto& point:extrema)
      if (std::find(support.points.begin(),support.points.end(),point)==support.points.end())
        support.points.push_back(point);
  }
}
} // namespace ftebroom::character
