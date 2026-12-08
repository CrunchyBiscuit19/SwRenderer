import System.Lighting.SwLighting;

[[vk::push_constant]]
SwLighting::LightsDrawPC lightsDrawPc;

float4 main(SwLighting::LightsDrawVSInput in) : SV_Position {
    return SwLighting::Marker::wireframeVertex(lightsDrawPc, in);
}
