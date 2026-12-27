// Portable encoding boundary for the existing deterministic showcase textures.
// Color/math authority remains in generate_showcase_assets.ps1. The input is
// row-major, straight RGBA8; PNG uses the same byte values and filter type 0.
using System;
using System.IO;
using System.IO.Compression;
using System.Text;

namespace Henka.Showcase.PngSource
{
    public static class Writer
    {
        private static readonly uint[] CrcTable = CreateCrcTable();

        private static uint[] CreateCrcTable()
        {
            uint[] table = new uint[256];
            for (int i = 0; i < table.Length; ++i)
            {
                uint value = (uint)i;
                for (int bit = 0; bit < 8; ++bit)
                    value = (value & 1U) != 0U ? 0xedb88320U ^ (value >> 1) : value >> 1;
                table[i] = value;
            }
            return table;
        }

        private static void WriteUInt32(Stream output, uint value)
        {
            output.WriteByte((byte)(value >> 24));
            output.WriteByte((byte)(value >> 16));
            output.WriteByte((byte)(value >> 8));
            output.WriteByte((byte)value);
        }

        private static uint UpdateCrc(uint crc, byte[] bytes)
        {
            foreach (byte value in bytes)
                crc = CrcTable[(int)((crc ^ value) & 0xffU)] ^ (crc >> 8);
            return crc;
        }

        private static void WriteChunk(Stream output, string name, byte[] bytes)
        {
            byte[] type = Encoding.ASCII.GetBytes(name);
            if (type.Length != 4)
                throw new ArgumentException("PNG chunk name must contain four ASCII bytes.");
            WriteUInt32(output, (uint)bytes.Length);
            output.Write(type, 0, type.Length);
            output.Write(bytes, 0, bytes.Length);
            WriteUInt32(output, UpdateCrc(UpdateCrc(0xffffffffU, type), bytes) ^ 0xffffffffU);
        }

        public static void WriteRgba32(Stream output, int width, int height, byte[] rgba)
        {
            if (output == null || !output.CanWrite || width <= 0 || height <= 0 || rgba == null)
                throw new ArgumentException("A writable PNG stream and positive RGBA dimensions are required.");
            int stride = checked(width * 4);
            if (rgba.Length != checked(stride * height))
                throw new ArgumentException("RGBA length must match the exact dimensions.");

            var compressed = new MemoryStream();
            try
            {
                // RFC 1950 zlib framing; DeflateStream supplies the RFC 1951
                // compressed bytes on both .NET Framework and modern .NET.
                compressed.WriteByte(0x78);
                compressed.WriteByte(0x9c);
                uint a = 1U, b = 0U;
                using (var deflate = new DeflateStream(compressed, CompressionLevel.Optimal, true))
                {
                    for (int y = 0; y < height; ++y)
                    {
                        int offset = checked(y * stride);
                        deflate.WriteByte(0); // PNG filter None
                        b = (b + a) % 65521U;
                        deflate.Write(rgba, offset, stride);
                        for (int i = offset; i < offset + stride; ++i)
                        {
                            a = (a + rgba[i]) % 65521U;
                            b = (b + a) % 65521U;
                        }
                    }
                }
                WriteUInt32(compressed, (b << 16) | a);

                byte[] signature = {137, 80, 78, 71, 13, 10, 26, 10};
                output.Write(signature, 0, signature.Length);
                using (var header = new MemoryStream(13))
                {
                    WriteUInt32(header, (uint)width);
                    WriteUInt32(header, (uint)height);
                    header.WriteByte(8); // 8 bits/channel
                    header.WriteByte(6); // RGBA
                    header.WriteByte(0); // compression
                    header.WriteByte(0); // filtering
                    header.WriteByte(0); // no interlace
                    WriteChunk(output, "IHDR", header.ToArray());
                }
                WriteChunk(output, "IDAT", compressed.ToArray());
                WriteChunk(output, "IEND", new byte[0]);
            }
            finally
            {
                compressed.Dispose();
            }
        }
    }
}
