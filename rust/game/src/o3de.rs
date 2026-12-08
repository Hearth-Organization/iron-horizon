//! The C++ game's O3DE material files (`*.material`: JSON, `propertyValues` with paths relative to the file) read into
//! the Rust renderer's materials, so both games wear the same pictures. Pictures are put on the graphics card once
//! each and shared.

use std::collections::HashMap;
use std::path::{Path, PathBuf};

use hearth_render::{DataKind, Material, Renderer, TextureId};
use serde_json::Value;

/// Pictures already on the graphics card, by file (and whether they went up as colour or as data).
#[derive(Default)]
pub struct Pictures {
    loaded: HashMap<(PathBuf, bool), Option<TextureId>>,
    /// Pictures that couldn't be read (said once each).
    pub notes: Vec<String>,
}

impl Pictures {
    /// The picture at `path` on the card: colour pictures as sRGB, the rest (normals, roughness) as data.
    pub fn get(&mut self, renderer: &mut Renderer, path: &Path, colour: bool) -> Option<TextureId> {
        let key = (path.to_path_buf(), colour);
        if let Some(t) = self.loaded.get(&key) {
            return *t;
        }
        let made = match image::open(path) {
            Ok(mut img) => {
                // no bigger than the graphics card takes
                let most = renderer.device().limits().max_texture_dimension_2d;
                if img.width() > most || img.height() > most {
                    img = img.resize(most, most, image::imageops::FilterType::Triangle);
                }
                let rgba = img.to_rgba8();
                let (w, h) = rgba.dimensions();
                let up = if colour { renderer.add_texture(&rgba, w, h) } else { renderer.add_data_texture(&rgba, w, h, DataKind::Linear) };
                up.map_err(|e| self.notes.push(format!("{}: {e}", path.display()))).ok()
            }
            Err(e) => {
                self.notes.push(format!("{}: {e}", path.display()));
                None
            }
        };
        self.loaded.insert(key, made);
        made
    }

    pub fn count(&self) -> usize {
        self.loaded.values().filter(|t| t.is_some()).count()
    }
}

fn num(v: &Value) -> Option<f32> {
    v.as_f64().map(|x| x as f32)
}

/// Reads an O3DE material file into a renderer material (its colour picture, normals and roughness picture, colour,
/// roughness, metal, cut-out leaves). A file that can't be read gives a plain grey and a note.
pub fn material(renderer: &mut Renderer, pictures: &mut Pictures, path: &Path) -> Material {
    let mut m = Material { roughness: 0.8, ..Material::default() };
    let text = match std::fs::read_to_string(path) {
        Ok(t) => t,
        Err(e) => {
            pictures.notes.push(format!("{}: {e}", path.display()));
            return m;
        }
    };
    let Ok(json) = serde_json::from_str::<Value>(&text) else {
        pictures.notes.push(format!("{}: not JSON", path.display()));
        return m;
    };
    let p = &json["propertyValues"];
    let dir = path.parent().unwrap_or(Path::new("."));
    let file = |k: &str| p[k].as_str().filter(|s| !s.is_empty()).map(|s| dir.join(s));
    if let Some(c) = p["baseColor.color"].as_array() {
        let c: Vec<f32> = c.iter().filter_map(num).collect();
        if c.len() >= 3 {
            m.color = [c[0], c[1], c[2], c.get(3).copied().unwrap_or(1.0)];
        }
    } else {
        m.color = [1.0; 4];
    }
    if let Some(f) = num(&p["baseColor.factor"]) {
        for k in 0..3 {
            m.color[k] *= f;
        }
    }
    if let Some(r) = num(&p["roughness.factor"]) {
        m.roughness = r;
    }
    if let Some(x) = num(&p["metallic.factor"]) {
        m.metallic = x;
    }
    if let Some(t) = file("baseColor.textureMap") {
        m.texture = pictures.get(renderer, &t, true);
    }
    if let Some(t) = file("normal.textureMap") {
        m.normal_map = pictures.get(renderer, &t, false);
    }
    // a grey roughness picture: the renderer reads roughness from green (and metal from blue, times a metal factor
    // that's 0 on these), and O3DE uses the picture as it is when there is one
    if let Some(t) = file("roughness.textureMap") {
        m.metal_rough_map = pictures.get(renderer, &t, false);
        if m.metal_rough_map.is_some() {
            m.roughness = 1.0;
        }
    }
    // O3DE's cut-out: drawn where the colour picture's alpha is over the factor (leaves, needles, grass)
    if p["opacity.mode"].as_str() == Some("Cutout") {
        m.alpha_cutoff = num(&p["opacity.factor"]).unwrap_or(0.5).clamp(0.05, 0.95);
    }
    // glowing (signal lenses, lamps): O3DE's emissive colour at an intensity in stops
    if p["emissive.enable"].as_bool() == Some(true) {
        if let Some(c) = p["emissive.color"].as_array() {
            let c: Vec<f32> = c.iter().filter_map(num).collect();
            let k = 2f32.powf(num(&p["emissive.intensity"]).unwrap_or(4.0) - 3.0);
            if c.len() >= 3 {
                m.emissive = [c[0] * k, c[1] * k, c[2] * k];
            }
        }
    }
    if p["general.doubleSided"].as_bool() == Some(true) {
        m.double_sided = true;
    }
    // the wind's bend on trees and grass (IHWind.materialtype's bend: how far 1 m up bends)
    if let Some(b) = num(&p["wind.bend"]) {
        m.sway = (b * 5.0).min(0.05);
    }
    m
}
