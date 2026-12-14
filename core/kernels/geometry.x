// Scalar layout operations shared by measurement and arrangement.
pub fn basis(int configured, int natural):int {
    return configured >= 0 ? configured : natural
}

pub fn intrinsic_aspect(int width, int height, int aspect_w, int aspect_h):bool {
    return width < 0 && height < 0 && aspect_w > 0 && aspect_h > 0
}
