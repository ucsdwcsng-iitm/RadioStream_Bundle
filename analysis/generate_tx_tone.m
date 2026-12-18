function outfile = generate_tx_tone(outfile, f_tone_hz, num_layers, bandwidth_mhz, ny_zone, amplitude, tone_on_all_layers)
%GENERATE_TX_TONE  Write one DL slot of a sine tone as a text file for the producer (dl_input of stream.cfg).
%
%   outfile = GENERATE_TX_TONE(outfile, f_tone_hz, num_layers, bandwidth_mhz, ny_zone, amplitude, tone_on_all_layers)
%     outfile             file to write                       ['tx_tone_10MHz.txt']
%     f_tone_hz           tone, relative to the carrier (Hz)  [10e6]
%     num_layers          1 or 2: channel 0 = DAC A, 1 = DAC B; set layers_dl to the same   [1]
%     bandwidth_mhz       100 (200 and 400: coming soon)      [100]
%     ny_zone             leave at 1; 2 exchanges I and Q (mirrored spectrum)                [1]
%     amplitude           0 to 1                              [0.8]
%     tone_on_all_layers  false: tone on channel 0 only       [true]
%
%   File: one hex word QQQQIIII per sample, 61440 samples per channel; the channels take turns every two samples.
%   Example (in the folder analysis):  generate_tx_tone('tx_tone_10MHz.txt', 10e6, 1);   then dl_input = ../analysis/tx_tone_10MHz.txt

    if nargin < 7 || isempty(tone_on_all_layers), tone_on_all_layers = true; end
    if nargin < 6 || isempty(amplitude),          amplitude    = 0.8;   end
    if nargin < 5 || isempty(ny_zone),            ny_zone      = 1;     end
    if nargin < 4 || isempty(bandwidth_mhz),      bandwidth_mhz = 100;  end
    if nargin < 3 || isempty(num_layers),         num_layers   = 1;     end
    if nargin < 2 || isempty(f_tone_hz),          f_tone_hz    = 10e6;  end
    if nargin < 1 || isempty(outfile),            outfile      = 'tx_tone_10MHz.txt'; end

    if ~ismember(num_layers, [1 2])
        error('num_layers must be 1 or 2 (got %g).', num_layers);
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

    % one slot of the tone, per channel
    Fs = 122.88e6 * bw_factor;                 % sample rate per channel
    Ns = 61440 * bw_factor;                    % samples per channel in one 0.5 ms slot
    sf = 2^14;                                 % full scale

    t  = (0:Ns-1).' / Fs;
    z  = amplitude * exp(1j * 2*pi * f_tone_hz * t);

    I = max(min(round(real(z) * sf),  32767), -32768);
    Q = max(min(round(imag(z) * sf),  32767), -32768);

    % interleave: blocks of 2 samples per channel
    Npairs = Ns / 2;
    Iw = zeros(2*num_layers, Npairs);
    Qw = zeros(2*num_layers, Npairs);
    for L = 1:num_layers
        r = (L-1)*2 + (1:2);
        if tone_on_all_layers || L == 1
            Iw(r(1), :) = I(1:2:end);  Qw(r(1), :) = Q(1:2:end);
            Iw(r(2), :) = I(2:2:end);  Qw(r(2), :) = Q(2:2:end);
        end
    end
    Iw = Iw(:);  Qw = Qw(:);

    % 16-bit two's complement, packed as QQQQIIII
    uI = mod(Iw, 2^16);
    uQ = mod(Qw, 2^16);
    if ny_zone == 1
        hi = uQ; lo = uI;
    else
        hi = uI; lo = uQ;
    end
    lines = [dec2hex(hi, 4), dec2hex(lo, 4)];

    fid = fopen(outfile, 'w');
    assert(fid ~= -1, 'Cannot open for writing: %s', outfile);
    fprintf(fid, '%c%c%c%c%c%c%c%c\n', lines.');
    fclose(fid);

    total_words = size(lines, 1);
    fprintf(['wrote %d words -> %s\n  layers=%d  bandwidth=%d MHz (%.2f Msps)  ' ...
             'zone=%d  tone=%.3f MHz\n  set stream.cfg: dl_input=../analysis/%s  layers_dl=%d\n'], total_words, outfile, num_layers, bandwidth_mhz, ...
             Fs/1e6, ny_zone, f_tone_hz/1e6, outfile, num_layers);
end
