import System.Lighting.SwLighting;
import System.Pick.SwPick;

[[vk::push_constant]]
SwLighting::LightsDrawPC lightsDrawPc;

SwPick::VSOutputOpaque main(SwLighting::LightsDrawVSInput in) {
    SwLight::Data light = lightsDrawPc.mLightsBuffer[in.mLightIndex];

    SwPick::VSOutputOpaque out;
    out.mPosition = SwLighting::Marker::solidVertex(lightsDrawPc, in);
    out.mAssetIndex = light.mAssetId;
    out.mInstanceIndex = light.mInstanceIndex;
    return out;
}
