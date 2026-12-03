struct VertexOutput
{
    float4 position : SV_Position;
    float3 color : COLOR0;
};

[shader("vertex")]
VertexOutput vertexMain(uint vertexId : SV_VertexID)
{
    VertexOutput output;
    output.position = float4(
        vertexId == 1 ? 0.75 : -0.75,
        vertexId == 2 ? 0.75 : -0.75,
        0.0,
        1.0);
    output.color = float3(
        vertexId == 0 ? 1.0 : 0.0,
        vertexId == 1 ? 1.0 : 0.0,
        vertexId == 2 ? 1.0 : 0.0);
    return output;
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target
{
    return float4(input.color, 1.0);
}
