import System.Lighting.SwLighting;

float4 main() : SV_Target {
    return float4(SwLighting::Marker::COLOR, 1.f);
}
