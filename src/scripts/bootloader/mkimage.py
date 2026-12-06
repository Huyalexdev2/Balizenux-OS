import struct
import sys

STAGE2_MAGIC = 0x425A5332
SECTOR_SIZE = 512
STAGE2_MAX_SECTORS = 64

def main():
    if len(sys.argv) != 6:
        sys.exit(1)

    stage1_path, stage2_path, kernel_path, initrd_path, out_img = sys.argv[1:6]

    with open(stage1_path, "rb") as f:
        stage1 = bytearray(f.read())
    with open(stage2_path, "rb") as f:
        stage2 = bytearray(f.read())
    with open(kernel_path, "rb") as f:
        kernel = f.read()
    with open(initrd_path, "rb") as f:
        initrd = f.read()

    if len(stage1) != SECTOR_SIZE:
        raise ValueError("stage1 must be 512 bytes")

    stage2_padded_len = STAGE2_MAX_SECTORS * SECTOR_SIZE
    if len(stage2) > stage2_padded_len:
        raise ValueError("stage2 exceeds 64 sectors")
    stage2.extend(b"\x00" * (stage2_padded_len - len(stage2)))

    kernel_lba = 1 + STAGE2_MAX_SECTORS
    kernel_sectors = (len(kernel) + SECTOR_SIZE - 1) // SECTOR_SIZE
    kernel_padded = kernel + b"\x00" * (kernel_sectors * SECTOR_SIZE - len(kernel))

    initrd_lba = kernel_lba + kernel_sectors
    initrd_sectors = (len(initrd) + SECTOR_SIZE - 1) // SECTOR_SIZE
    initrd_padded = initrd + b"\x00" * (initrd_sectors * SECTOR_SIZE - len(initrd))

    magic = struct.unpack_from("<I", stage2, 8)[0]
    if magic != STAGE2_MAGIC:
        raise ValueError("stage2 magic mismatch")

    struct.pack_into(
        "<IIIII",
        stage2,
        12,
        kernel_lba,
        kernel_sectors,
        initrd_lba,
        initrd_sectors,
        len(initrd),
    )

    image = bytearray()
    image.extend(stage1)
    image.extend(stage2)
    image.extend(kernel_padded)
    image.extend(initrd_padded)

    min_size = 16 * 1024 * 1024
    if len(image) < min_size:
        image.extend(b"\x00" * (min_size - len(image)))

    with open(out_img, "wb") as f:
        f.write(image)

if __name__ == "__main__":
    main()
