# ContentVec (the RVC project's hubert_base.pt) written out as ONNX for Max Studio - without torch and without running the
# checkpoint's pickle: the weights come from ptread.py, the graph is written here from the published architecture (the
# same as contentvec.py, which is the reference this is checked against), the ONNX protobuf by a small encoder below.
#
#   python3 cv_onnx.py hubert_base.pt out_dir [layers]
# writes  contentvec_l9.onnx    audio [1,1,N] (16 kHz) + norm_mean, norm_var [1,512,1] -> features [1,T,768] (layer 9)
#                               frame_mask [1,T,1]: 1 for the audio's frames, 0 for padding (a fixed-size run)
#         contentvec_stats.onnx audio [1,1,N] -> sum, sumsq [1,512] (the first conv's output; its statistics over the
#                               whole take are what the model normalises with - fairseq's group norm over the clip)
# T = (N - 400) / 320 + 1 frames, 20 ms each.
import sys, os, struct, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ptread

# ---- a minimal protobuf / ONNX encoder (field numbers from onnx.proto3) ----
def varint(n):
    out = bytearray()
    n &= (1 << 64) - 1
    while True:
        b = n & 0x7F; n >>= 7
        if n: out.append(b | 0x80)
        else: out.append(b); return bytes(out)
def key(f, wt): return varint((f << 3) | wt)
def f_int(f, v): return key(f, 0) + varint(int(v))
def f_bytes(f, b): return key(f, 2) + varint(len(b)) + b
def f_str(f, s): return f_bytes(f, s.encode())
def f_float(f, v): return key(f, 5) + struct.pack('<f', v)

FLOAT, INT64 = 1, 7
def tensor(name, arr):
    arr = np.ascontiguousarray(arr)
    dt = FLOAT if arr.dtype == np.float32 else INT64
    b = b''.join(f_int(1, d) for d in arr.shape) + f_int(2, dt) + f_str(8, name) + f_bytes(9, arr.tobytes())
    return b
def attr(name, v):
    b = f_str(1, name)
    if isinstance(v, float): return b + f_float(2, v) + f_int(20, 1)
    if isinstance(v, int): return b + f_int(3, v) + f_int(20, 2)
    if isinstance(v, (list, tuple)): return b + b''.join(f_int(8, i) for i in v) + f_int(20, 7)
    raise TypeError(v)
def value_info(name, dims):
    shape = b''.join(f_bytes(1, f_int(1, d) if isinstance(d, int) else f_str(2, d)) for d in dims)
    tt = f_int(1, FLOAT) + f_bytes(2, shape)
    return f_str(1, name) + f_bytes(2, f_bytes(1, tt))

class Graph:
    def __init__(self): self.nodes, self.inits, self.n = [], [], 0
    def init(self, name, arr): self.inits.append(tensor(name, arr)); return name
    def op(self, typ, ins, nout=1, **at):
        self.n += 1; outs = [f'{typ.lower()}_{self.n}_{i}' for i in range(nout)]
        b = b''.join(f_str(1, i) for i in ins) + b''.join(f_str(2, o) for o in outs) + f_str(3, f'n{self.n}') + f_str(4, typ)
        b += b''.join(f_bytes(5, attr(k, v)) for k, v in at.items())
        self.nodes.append(b); return outs[0] if nout == 1 else outs
    def save(self, path, inputs, outputs, name):
        g = b''.join(f_bytes(1, n) for n in self.nodes) + f_str(2, name) + b''.join(f_bytes(5, t) for t in self.inits)
        g += b''.join(f_bytes(11, value_info(n, d)) for n, d in inputs) + b''.join(f_bytes(12, value_info(n, d)) for n, d in outputs)
        m = f_int(1, 8) + f_str(2, 'Max Studio cv_onnx.py') + f_bytes(7, g) + f_bytes(8, f_str(1, '') + f_int(2, 17))
        open(path, 'wb').write(m)

def gelu(g, x):
    c = g.init(f'c_sqrt2_{g.n}', np.array(np.sqrt(2.0), np.float32)); one = g.init(f'c_one_{g.n}', np.array(1.0, np.float32)); half = g.init(f'c_half_{g.n}', np.array(0.5, np.float32))
    e = g.op('Erf', [g.op('Div', [x, c])])
    return g.op('Mul', [g.op('Mul', [x, g.op('Add', [e, one])]), half])

def build(W, out_dir, layers=9):
    f32 = lambda a: np.ascontiguousarray(a, np.float32)
    # the statistics model
    g = Graph()
    y = g.op('Conv', ['audio', g.init('w0', f32(W['feature_extractor.conv_layers.0.0.weight']))], strides=[5])
    ax = g.init('axes', np.array([2], np.int64))
    s1 = g.op('ReduceSum', [y, ax], keepdims=0); s2 = g.op('ReduceSum', [g.op('Mul', [y, y]), ax], keepdims=0)
    g.nodes.append(f_str(1, s1) + f_str(2, 'sum') + f_str(3, 'id1') + f_str(4, 'Identity'))
    g.nodes.append(f_str(1, s2) + f_str(2, 'sumsq') + f_str(3, 'id2') + f_str(4, 'Identity'))
    g.save(os.path.join(out_dir, 'contentvec_stats.onnx'), [('audio', [1, 1, 'N'])], [('sum', [1, 512]), ('sumsq', [1, 512])], 'contentvec_stats')

    # the features model
    g = Graph()
    y = g.op('Conv', ['audio', g.init('w0', f32(W['feature_extractor.conv_layers.0.0.weight']))], strides=[5])
    eps = g.init('eps5', np.array(1e-5, np.float32))
    y = g.op('Div', [g.op('Sub', [y, 'norm_mean']), g.op('Sqrt', [g.op('Add', ['norm_var', eps])])])
    y = g.op('Add', [g.op('Mul', [y, g.init('gn_g', f32(W['feature_extractor.conv_layers.0.2.weight'])[None, :, None])]),
                     g.init('gn_b', f32(W['feature_extractor.conv_layers.0.2.bias'])[None, :, None])])
    y = gelu(g, y)
    for i in range(1, 7):
        w = f32(W[f'feature_extractor.conv_layers.{i}.0.weight'])
        y = gelu(g, g.op('Conv', [y, g.init(f'w{i}', w)], strides=[2]))
    x = g.op('Transpose', [y], perm=[0, 2, 1])                                     # [1,T,512]
    x = g.op('LayerNormalization', [x, g.init('ln_g', f32(W['layer_norm.weight'])), g.init('ln_b', f32(W['layer_norm.bias']))], axis=-1, epsilon=1e-5)
    x = g.op('Add', [g.op('MatMul', [x, g.init('proj_w', f32(W['post_extract_proj.weight']).T)]), g.init('proj_b', f32(W['post_extract_proj.bias']))])
    v = W['encoder.pos_conv.0.weight_v'].astype(np.float64); gg = W['encoder.pos_conv.0.weight_g'].astype(np.float64)
    wn = f32(gg * v / np.sqrt((v ** 2).sum(axis=(0, 1), keepdims=True)))
    # padded frames (a fixed-size run longer than the audio): zero before the positional conv (as the unpadded model's
    # own zero padding), and never attended to
    x = g.op('Mul', [x, 'frame_mask'])
    pc = g.op('Conv', [g.op('Transpose', [x], perm=[0, 2, 1]), g.init('pos_w', wn), g.init('pos_b', f32(W['encoder.pos_conv.0.bias']))], group=16, pads=[64, 64])
    # SamePad: the last frame dropped
    st, en, axs = g.init('sl_s', np.array([0], np.int64)), g.init('sl_e', np.array([-1], np.int64)), g.init('sl_a', np.array([2], np.int64))
    pc = gelu(g, g.op('Slice', [pc, st, en, axs]))
    x = g.op('Add', [x, g.op('Transpose', [pc], perm=[0, 2, 1])])
    x = g.op('LayerNormalization', [x, g.init('eln_g', f32(W['encoder.layer_norm.weight'])), g.init('eln_b', f32(W['encoder.layer_norm.bias']))], axis=-1, epsilon=1e-5)
    s4 = g.init('shape4', np.array([1, -1, 12, 64], np.int64)); s3 = g.init('shape3', np.array([1, -1, 768], np.int64))
    scale = g.init('qscale', np.array(64 ** -0.5, np.float32))
    kb = g.op('Mul', [g.op('Sub', ['frame_mask', g.init('one_m', np.array(1.0, np.float32))]), g.init('big', np.array(1e4, np.float32))])
    kb = g.op('Reshape', [kb, g.init('shape_kb', np.array([1, 1, 1, -1], np.int64))])     # [1,1,1,T]
    for i in range(layers):
        p = f'encoder.layers.{i}.'
        lin = lambda t, n: g.op('Add', [g.op('MatMul', [t, g.init(f'{i}_{n}_w', f32(W[p + n + '.weight']).T)]), g.init(f'{i}_{n}_b', f32(W[p + n + '.bias']))])
        q = g.op('Mul', [lin(x, 'self_attn.q_proj'), scale]); k = lin(x, 'self_attn.k_proj'); vv = lin(x, 'self_attn.v_proj')
        q = g.op('Transpose', [g.op('Reshape', [q, s4])], perm=[0, 2, 1, 3])
        k = g.op('Transpose', [g.op('Reshape', [k, s4])], perm=[0, 2, 3, 1])
        vv = g.op('Transpose', [g.op('Reshape', [vv, s4])], perm=[0, 2, 1, 3])
        a = g.op('Softmax', [g.op('Add', [g.op('MatMul', [q, k]), kb])], axis=-1)
        o = g.op('Reshape', [g.op('Transpose', [g.op('MatMul', [a, vv])], perm=[0, 2, 1, 3]), s3])
        x = g.op('Add', [x, lin(o, 'self_attn.out_proj')])
        x = g.op('LayerNormalization', [x, g.init(f'{i}_aln_g', f32(W[p + 'self_attn_layer_norm.weight'])), g.init(f'{i}_aln_b', f32(W[p + 'self_attn_layer_norm.bias']))], axis=-1, epsilon=1e-5)
        h = lin(gelu(g, lin(x, 'fc1')), 'fc2')
        x = g.op('Add', [x, h])
        x = g.op('LayerNormalization', [x, g.init(f'{i}_fln_g', f32(W[p + 'final_layer_norm.weight'])), g.init(f'{i}_fln_b', f32(W[p + 'final_layer_norm.bias']))], axis=-1, epsilon=1e-5)
    g.nodes.append(f_str(1, x) + f_str(2, 'features') + f_str(3, 'id_out') + f_str(4, 'Identity'))
    g.save(os.path.join(out_dir, f'contentvec_l{layers}.onnx'), [('audio', [1, 1, 'N']), ('norm_mean', [1, 512, 1]), ('norm_var', [1, 512, 1]), ('frame_mask', [1, 'T', 1])],
           [('features', [1, 'T', 768])], f'contentvec_l{layers}')

if __name__ == '__main__':
    W = {k: v for k, v in ptread.read(sys.argv[1])['model'].items() if hasattr(v, 'astype')}
    build(W, sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 9)
    print('written', sys.argv[2])
