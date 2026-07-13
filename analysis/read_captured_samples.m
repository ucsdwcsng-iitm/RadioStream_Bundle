function iq = read_captured_samples(fname, num_layers, ny_zone)
%READ_CAPTURED_SAMPLES  Read an RFSoC UL capture into per-layer complex IQ.
%
%   iq = READ_CAPTURED_SAMPLES(fname, num_layers, ny_zone)
%
%   Reads the raw uint16 capture written by consumer_dpdk (the `ul_output` file,
%   e.g. host/dpdk/ul_slot_data.bin), de-multiplexes it into `num_layers`
%   streams, and returns complex baseband IQ.
%
%   Inputs
%     fname       path to the capture file (interleaved uint16 IQ)
%     num_layers  number of layers/streams: 1, 2, 4, or 8
%                 (must match `layers` in stream.cfg / the loaded bitstream)
%     ny_zone     Nyquist zone of the RFDC: 1 or 2
%                 (must match the zone set in fpga/board_setup.ipynb)
%
%   Output
%     iq          [num_layers x N] complex double, scaled to +/-1 (LSB = 2^-14)
%                 Row k is layer k. iq(k,:) is that layer's IQ stream.
%
%   Data layout (from the FPGA UL packing)
%     The file is a stream of int16 words. Samples are grouped in blocks of
%     (4 * num_layers) words; within each block every layer occupies 4
%     consecutive words = two IQ samples (I,Q,I,Q). Nyquist zone 2 swaps I/Q.
%
%   Examples
%     % single layer, zone 2
%     iq = read_captured_samples('../host/dpdk/ul_slot_data.bin', 1, 2);
%     plot(real(iq(1,:)));
%
%     % four layers, zone 1 — phase offset between layer 1 and 2
%     iq = read_captured_samples('../host/dpdk/ul_slot_data.bin', 4, 1);
%     phi12 = rad2deg(angle(sum(iq(1,:) .* conj(iq(2,:)))));
%
%   This is a plain reader only — bring your own downstream processing.

    if nargin < 3, ny_zone   = 1; end
    if nargin < 2, num_layers = 1; end
    if ~ismember(num_layers, [1 2 4 8])
        error('num_layers must be 1, 2, 4, or 8 (got %g).', num_layers);
    end
    if ~ismember(ny_zone, [1 2])
        error('ny_zone must be 1 or 2 (got %g).', ny_zone);
    end

    % ---- Load raw uint16 words ----
    fid = fopen(fname, 'rb');
    assert(fid ~= -1, 'Cannot open file: %s', fname);
    u = fread(fid, inf, 'uint16=>uint16');
    fclose(fid);

    % ---- De-mux into per-layer word streams ----
    words_per_layer = 4;                       % 2 complex samples (I,Q,I,Q)
    block = words_per_layer * num_layers;      % words per interleaving block
    keep  = floor(numel(u) / block) * block;   % drop any ragged tail
    if keep == 0
        error(['File "%s" has %d words — fewer than one %d-layer block ' ...
               '(%d words). Wrong num_layers, or empty capture?'], ...
               fname, numel(u), num_layers, block);
    end
    u = u(1:keep);
    U = reshape(u, block, []);                 % [block x Nblocks]

    % ---- Convert each layer's words -> complex IQ ----
    scale = 2^14;                              % LSB weight (Q1.14-ish)
    N  = numel(U(1:words_per_layer, :)) / 2;   % complex samples per layer
    iq = complex(zeros(num_layers, N));

    for L = 1:num_layers
        rows = (L-1)*words_per_layer + (1:words_per_layer);
        w = reshape(U(rows, :), 1, []);        % this layer's words, in order

        % two's-complement int16 -> double
        a = double(typecast(uint16(w(1:2:end)), 'int16'));   % first word of each pair
        b = double(typecast(uint16(w(2:2:end)), 'int16'));   % second word of each pair

        if ny_zone == 1
            iq(L, :) = complex(a, b) / scale;   % (I, Q)
        else
            iq(L, :) = complex(b, a) / scale;   % zone 2: I/Q swapped
        end
    end
end
