components {
  id: "smoke"
  component: "/main/smoke.particlefx"
  position { z: -0.2 }
}
components {
  id: "sparks"
  component: "/main/sparks.particlefx"
  position { z: 0.2 }
}
embedded_components {
  id: "sprite"
  type: "sprite"
  data: "default_animation: \"down\"\n"
  "material: \"/builtins/materials/sprite.material\"\n"
  "textures {\n"
  "  sampler: \"texture_sampler\"\n"
  "  texture: \"/main/people0.tilesource\"\n"
  "}\n"
}
