// Source for the optional Series X renderer qualification. Bind only one word.
RWByteAddressBuffer result : register(u0);
[RootSignature("UAV(u0)")]
[numthreads(1, 1, 1)]
void main()
{
    result.Store(0, 0x4e58474c);
}
