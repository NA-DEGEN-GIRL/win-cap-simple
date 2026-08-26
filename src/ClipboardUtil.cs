using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;

namespace WinCapSimple
{
    internal enum ClipboardImageFormat
    {
        Png,
        Bitmap
    }

    internal static class ClipboardUtil
    {
        public static ClipboardImageFormat PreferredFormat = ClipboardImageFormat.Png;

        public static void SetImage(Bitmap bitmap)
        {
            DataObject data = new DataObject();
            MemoryStream pngStream = null;
            if (PreferredFormat == ClipboardImageFormat.Png)
            {
                pngStream = CreatePngStream(bitmap);
                data.SetData("PNG", false, pngStream);
            }
            data.SetData(DataFormats.Bitmap, true, bitmap);

            try
            {
                ExternalException lastError = null;
                for (int attempt = 0; attempt < 6; attempt++)
                {
                    try
                    {
                        if (pngStream != null)
                        {
                            pngStream.Position = 0;
                        }
                        Clipboard.SetDataObject(data, true);
                        return;
                    }
                    catch (ExternalException ex)
                    {
                        lastError = ex;
                        Thread.Sleep(25);
                    }
                }

                if (lastError != null)
                {
                    throw lastError;
                }

                throw new ExternalException("Could not set clipboard data.");
            }
            finally
            {
                if (pngStream != null)
                {
                    pngStream.Dispose();
                }
            }
        }

        internal static MemoryStream CreatePngStream(Bitmap bitmap)
        {
            MemoryStream stream = new MemoryStream();
            bitmap.Save(stream, ImageFormat.Png);
            stream.Position = 0;
            return stream;
        }
    }
}
