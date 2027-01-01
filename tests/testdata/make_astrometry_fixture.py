#!/usr/bin/env python3
# Regenerate pi_astrometry.xisf: a minimal monolithic XISF file carrying an
# astrometric solution laid out as PixInsight 1.9.6 writes one (XISF
# specification, Revision 1): the reference point as two inline F64Vector
# properties, the linear matrix as an inline F64Matrix, control points as
# F64Matrix attachments (one plain, one compressed), and Float64 scalars in
# the value attribute. The reference point, the matrix and the scalars are
# those of a real solved frame (NGC 1365, 2026-12-31); the control points are
# made up. All have more digits than libXISF's Variant::toString() keeps,
# which is what tests/test_io.cpp (xisf_astrometric_solution_keeps_full_precision)
# checks. Keep the values below in step with that test.
import base64, os, struct, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
W = H = 16

REF_CELESTIAL = [55.248510357232, -35.280151534591]          # degrees
REF_IMAGE     = [4764.0176094776, 3176.0150481664]           # PixInsight image coordinates
MATRIX        = [-3.402915075737069e-05, -2.095058658058297e-04,
                  2.094606468979949e-04, -3.406799546956813e-05]   # degrees per pixel
CP_IMAGE      = [4701.2361450195, 3120.8823242188,
                 4835.9072265625, 3204.4411621094,
                 4760.1137695313, 3251.6572265625]
CP_CELESTIAL  = [55.263417129385, -35.291204873116,
                 55.239981540672, -35.265873310944,
                 55.230127845563, -35.281940027718]
CENTER_RA     = "55.24850972191542"
CENTER_DEC    = "-35.28015117169696"
GRID_DELTA    = "0.0016910381763146735"

def f64(values):
    return struct.pack('<%dd' % len(values), *values)

def shuffle(buf, item):
    # XISF byte shuffling: all first bytes, then all second bytes, ...
    n = len(buf) // item
    return bytes(buf[i * item + b] for b in range(item) for i in range(n))

def b64(values):
    return base64.b64encode(f64(values)).decode()

def build(header_len, pix_off, cp_off, cpz_off, cpz_len):
    ns = 'AstrometricSolution:'
    props = (
        f'<Property id="{ns}Version" type="String">1.0</Property>'
        f'<Property id="{ns}ProjectionSystem" type="String">Gnomonic</Property>'
        f'<Property id="{ns}ReferenceCelestialCoordinates" type="F64Vector" length="2" '
        f'location="inline:base64">{b64(REF_CELESTIAL)}</Property>'
        f'<Property id="{ns}ReferenceImageCoordinates" type="F64Vector" length="2" '
        f'location="inline:base64">{b64(REF_IMAGE)}</Property>'
        f'<Property id="{ns}LinearTransformationMatrix" type="F64Matrix" rows="2" columns="2" '
        f'location="inline:base64">{b64(MATRIX)}</Property>'
        f'<Property id="{ns}ControlPoints:Image" type="F64Matrix" rows="3" columns="2" '
        f'location="attachment:{cp_off}:48"/>'
        f'<Property id="{ns}ControlPoints:Celestial" type="F64Matrix" rows="3" columns="2" '
        f'compression="zlib+sh:48:8" location="attachment:{cpz_off}:{cpz_len}"/>'
        f'<Property id="Observation:Center:RA" type="Float64" value="{CENTER_RA}"/>'
        f'<Property id="Observation:Center:Dec" type="Float64" value="{CENTER_DEC}"/>'
        f'<Property id="PCL:AstrometricSolution:Grid:ProjectionToImage:Delta" type="Float64" '
        f'value="{GRID_DELTA}"/>')
    xml = (f'<?xml version="1.0" encoding="UTF-8"?>'
           f'<xisf version="1.0" xmlns="http://www.pixinsight.com/xisf">'
           f'<Image geometry="{W}:{H}:1" sampleFormat="Float32" bounds="0:1" '
           f'colorSpace="Gray" location="attachment:{pix_off}:{4 * W * H}">'
           f'{props}</Image></xisf>').encode()
    assert len(xml) <= header_len, "XML too large for the header block"
    return xml + b' ' * (header_len - len(xml))

pixels = struct.pack('<%df' % (W * H), *[i / (W * H - 1) for i in range(W * H)])
cp     = f64(CP_IMAGE)
cpz    = zlib.compress(shuffle(f64(CP_CELESTIAL), 8), 9)

pix_off = 4096
cp_off  = pix_off + len(pixels)
cpz_off = cp_off + len(cp)
header  = build(pix_off - 16, pix_off, cp_off, cpz_off, len(cpz))

with open(os.path.join(HERE, 'pi_astrometry.xisf'), 'wb') as f:
    f.write(b'XISF0100')
    f.write(struct.pack('<I', len(header)))
    f.write(b'\x00' * 4)
    f.write(header + pixels + cp + cpz)
print('pi_astrometry.xisf written,', 16 + len(header) + len(pixels) + len(cp) + len(cpz), 'bytes')
