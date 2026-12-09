import System.Lighting.SwLighting;
import System.Pick.SwPick;

[[vk::push_constant]]
SwLighting::LightsDrawPC lightsDrawPc;

SwPick::VSOutputOpaque main(SwLighting::LightsDrawVSInput in) {
    SwPick::VSOutputOpaque out;
    out.mPosition = SwLighting::Marker::transformVertex(lightsDrawPc, in);
    out.mAssetIndex = SwPick::LIGHT_ASSET_INDEX;
    out.mInstanceIndex = in.mLightIndex;
    return out;
}
