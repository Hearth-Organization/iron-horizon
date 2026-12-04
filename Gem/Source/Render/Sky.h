#pragma once

#include <AzCore/Component/EntityId.h>

namespace IronHorizon::Sky
{
    //! Time of day. The sun stands where it really would over the line (40 degrees north, early autumn) at that hour,
    //! and everything that follows the sun follows it: the sunlight's colour and strength (warm and weak low down,
    //! white at midday, moonlight at night), the physical sky, the ambient light from the sky around, and the haze,
    //! which takes the colour of the horizon. Hours 0-24, solar time; 6.4 is the dawn the line was first lit for.
    struct Entities
    {
        AZ::EntityId sun;          // directional light with the physical sky on it
        AZ::EntityId globalSky;    // the image-based (ambient) light
        AZ::EntityId environment;  // the post-process environment (for the haze)
    };
    //! Returns false until the scene is ready; call again until it returns true.
    bool Apply(const Entities& entities, double hours);
    //! Extra stops on top, for tuning by eye (ih_skytune): the sunlight, the sky, the light from all round.
    void Tune(float light, float sky, float ambient);
    //! The haze by eye (ih_haze): its density (below 0: the level's own), and the top of the layer it fills in metres
    //! (0: no layer, it fills all the air, the sky included; 700 by default).
    void TuneHaze(float density, float top);
    //! The weather (Game/Weather): cloud cover and fog, 0..1 each. Cloud dims and greys the sun, hides its disc, darkens
    //! the sky and thickens the haze; fog fills all the air. Applied at the next Apply.
    void SetWeather(float cloud, float fog);
    //! Fog lying in the valleys (Game/Weather), 0..1: a dense layer a few hundred feet deep over the valley floors, the
    //! ridges clear above it. Applied at the next Apply.
    void SetValleyFog(float amount);
    //! The light from all round, and what reflections show of the sky (Dec 4): our own skies (Tools/make_sky_ibl.py: a
    //! clear sky, and the CIE overcast sky under cloud) instead of the level's photo of a desert; `ours` false brings the
    //! photo back. The extra stops match their brightness to the photo's (set by eye, ih_ibl). Applied at the next Apply.
    void SetSkyImages(bool ours, float clearStops, float overcastStops);
    //! The sun's height above the horizon at that hour, in degrees (below zero at night).
    double SunElevation(double hours);
} // namespace IronHorizon::Sky
