function outfile = generate_tx_tone(outfile, f_tone_hz, num_layers, bandwidth_mhz, ny_zone, amplitude, tone_on_all_layers)
%GENERATE_TX_TONE  Write a DL sine-tone waveform for the RFSoC streaming host.
%
%   outfile = GENERATE_TX_TONE(outfile, f_tone_hz, num_layers, bandwidth_mhz, ...
%                              ny_zone, amplitude, tone_on_all_layers)
%
%   Generates ONE slot of a complex sine tone and writes it as the text hex
%   file that producer_dpdk reads (the `dl_input` in stream.cfg). The producer
%   loops this one slot for the whole run, so one slot is all you need.
%
%   This is the transmit counterpart to read_captured_samples.m. Uses only base
%   MATLAB/Octave (no toolboxes).
%
%   Inputs (all optional; shown with defaults)
%     outfile             output path         ['tx_tone_10MHz.txt']
%     f_tone_hz           baseband tone (Hz)  [10e6]  -> +10 MHz from the NCO
%     num_layers          1, 2, 4, or 8       [1]     -> ADCs/DACs A,B,C,D...
%     bandwidth_mhz       100 | 200 | 400     [100]   -> 122.88/245.76/491.52 MHz
%     ny_zone             1 or 2              [1]     -> see "Nyquist zone" below
%     amplitude           0..1 before scaling [0.8]
%     tone_on_all_layers  true|false          [true]  -> false = tone on layer 1 only
%
%   Output
%     outfile   path actually written. Point `dl_input` in stream.cfg at it,
%               and set `layers`/`bandwidth` to match what you pass here.
%
%   How the TX file is packed (what the FPGA expects)
%     One line = one 32-bit hex word = one complex sample. On the wire the word
%     is I(16-bit) then Q(16-bit) ("I I Q Q"), full-scale +/-1 with LSB = 2^-14.
%     Because the host is little-endian, "I-first-on-wire" is written with I in
%     the LOW half of the hex word (line = <Qhex><Ihex>). For >1 layer, samples
%     are block-interleaved by layer: each block holds 2 samples per layer, in
%     order layer 1, 2, ... (DAC A, B, ...), then the next block, and so on.
%
%   Nyquist zone
%     In zone 2 the radio transmits the DAC's 2nd-Nyquist image, which is a
%     frequency-mirrored (spectrally inverted) copy of the baseband. To land the
%     tone where you intend, you pre-compensate by REVERSING I and Q (equivalent
%     to conjugating the baseband, which flips the tone's sign so the image folds
%     it back to +f). So: zone 1 -> word is (I,Q); zone 2 -> word is (Q,I). This
%     must match the `ny_zone` you set in fpga/board_setup.ipynb (and in the
%     reader, read_captured_samples.m).
%
%   Examples
%     % SISO, 100 MHz (122.88 Msps), Nyquist zone 1, 10 MHz tone:
%     generate_tx_tone('tx_tone_10MHz.txt', 10e6, 1, 100, 1);
%
%     % 4 layers, 400 MHz, zone 2 (tone on all layers):
%     generate_tx_tone('tx_4L_400.txt', 10e6, 4, 400, 2);

    if nargin < 7 || isempty(tone_on_all_layers), tone_on_all_layers = true; end
    if nargin < 6 || isempty(amplitude),          amplitude    = 0.8;   end
    if nargin < 5 || isempty(ny_zone),            ny_zone      = 1;     end
    if nargin < 4 || isempty(bandwidth_mhz),      bandwidth_mhz = 100;  end
    if nargin < 3 || isempty(num_layers),         num_layers   = 1;     end
    if nargin < 2 || isempty(f_tone_hz),          f_tone_hz    = 10e6;  end
    if nargin < 1 || isempty(outfile),            outfile      = 'tx_tone_10MHz.txt'; end

    if ~ismember(num_layers, [1 2 4 8])
        error('num_layers must be 1, 2, 4, or 8 (got %g).', num_layers);
    end
    switch bandwidth_mhz
        case 100, bw_factor = 1;
        case 200, bw_factor = 2;
        case 400, bw_factor = 4;
        otherwise, error('bandwidth_mhz must be 100, 200, or 400 (got %g).', bandwidth_mhz);
    end
    if ~ismember(ny_zone, [1 2])
        error('ny_zone must be 1 or 2 (got %g).', ny_zone);
    end

    % ---- Per-layer tone: one slot = 61440 * bw_factor complex samples ----
    Fs = 122.88e6 * bw_factor;                 % per-layer sample rate (Hz)
    Ns = 61440 * bw_factor;                    % per-layer samples in one 0.5 ms slot
    sf = 2^14;                                 % int16 scale (LSB = 2^-14)

    t  = (0:Ns-1).' / Fs;
    z  = amplitude * exp(1j * 2*pi * f_tone_hz * t);   % complex baseband tone

    I = max(min(round(real(z) * sf),  32767), -32768); % clip to int16
    Q = max(min(round(imag(z) * sf),  32767), -32768);

    % ---- Block-interleave by layer: 2 samples per layer per block ----
    % Word rows per block: layer l occupies rows (l-1)*2 + [1 2] = samples 2p, 2p+1.
    Npairs = Ns / 2;                           % blocks (2 samples each)
    Iw = zeros(2*num_layers, Npairs);
    Qw = zeros(2*num_layers, Npairs);
    for L = 1:num_layers
        r = (L-1)*2 + (1:2);
        if tone_on_all_layers || L == 1
            Iw(r(1), :) = I(1:2:end);  Qw(r(1), :) = Q(1:2:end);   % sample 2p
            Iw(r(2), :) = I(2:2:end);  Qw(r(2), :) = Q(2:2:end);   % sample 2p+1
        end
        % else leave zeros (silent layer)
    end
    Iw = Iw(:);  Qw = Qw(:);                    % column-major -> word stream

    % ---- 16-bit two's-complement, then pack per Nyquist zone ----
    uI = mod(Iw, 2^16);                         % handles negatives correctly
    uQ = mod(Qw, 2^16);
    if ny_zone == 1
        hi = uQ; lo = uI;   % word = (Q<<16)|I  -> little-endian wire = I, then Q
    else
        hi = uI; lo = uQ;   % zone 2: reverse I/Q to cancel the DAC image
    end
    lines = [dec2hex(hi, 4), dec2hex(lo, 4)];   % Nx8 char matrix, one word per row

    % ---- Write ----
    fid = fopen(outfile, 'w');
    assert(fid ~= -1, 'Cannot open for writing: %s', outfile);
    fprintf(fid, '%c%c%c%c%c%c%c%c\n', lines.');   % each row = 8 hex chars + newline
    fclose(fid);

    total_words = size(lines, 1);               % = num_layers * bw_factor * 61440
    fprintf(['wrote %d words -> %s\n  layers=%d  bandwidth=%d MHz (%.2f Msps)  ' ...
             'zone=%d  tone=%.3f MHz\n  set stream.cfg: dl_input=%s  layers=%d  ' ...
             'bandwidth=%d\n'], total_words, outfile, num_layers, bandwidth_mhz, ...
             Fs/1e6, ny_zone, f_tone_hz/1e6, outfile, num_layers, bandwidth_mhz);
end
