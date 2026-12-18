function iq = read_captured_samples(fname, num_layers, ny_zone)
%READ_CAPTURED_SAMPLES  Read a UL recording of the consumer (ul_output of stream.cfg) as complex samples.
%
%   iq = READ_CAPTURED_SAMPLES(fname, num_layers, ny_zone)
%     fname       the recording, e.g. '../host/ul_slot_data.bin'
%     num_layers  1, 2 or 4: must be layers_ul of stream.cfg (checked against <fname>.info if it is there)
%     ny_zone     leave at 1 (default); 2 exchanges I and Q (mirrored spectrum)
%     iq          [num_layers x N] complex, full scale +/-1 (LSB 2^-14); row k is channel k-1
%
%   File: int16 words I,Q,I,Q; the channels take turns every two samples (4 words per channel).
%   Example:  iq = read_captured_samples('../host/ul_slot_data.bin', 1);  plot(real(iq(1,:)));

    if nargin < 3, ny_zone   = 1; end
    if nargin < 2, num_layers = 1; end
    if ~ismember(num_layers, [1 2 4])
        error('num_layers must be 1, 2 or 4 (got %g).', num_layers);
    end
    if ~ismember(ny_zone, [1 2])
        error('ny_zone must be 1 or 2 (got %g).', ny_zone);
    end

    fid = fopen(fname, 'rb');
    if fid == -1
        error('Can not open %s: check the path (relative to the current folder of MATLAB).', fname);
    end
    u = fread(fid, inf, 'uint16=>uint16');
    fclose(fid);

    % <file>.info from sink_file: the number of channels it recorded
    info = [fname '.info'];
    if exist(info, 'file')
        txt = fileread(info);
        k = strfind(txt, 'channels ');
        if ~isempty(k)
            ch = sscanf(txt(k(1):end), 'channels %d', 1);
            if ~isempty(ch) && ch ~= num_layers
                error('%s was recorded with %d channel(s) (layers_ul in stream.cfg), but num_layers is %d.', fname, ch, num_layers);
            end
        end
    end
    words_per_slot = 61440 * 2 * num_layers;   % 61440 samples per channel and slot, I and Q
    if numel(u) == 0 || mod(numel(u), words_per_slot) ~= 0
        error(['%s does not hold whole slots of %d channel(s) (%d bytes each). ' ...
               'num_layers must be layers_ul of stream.cfg.'], fname, num_layers, 2 * words_per_slot);
    end

    % split into channels: blocks of 4 words per channel
    words_per_layer = 4;
    block = words_per_layer * num_layers;
    keep  = floor(numel(u) / block) * block;
    if keep == 0
        error(['File "%s" has %d words — fewer than one %d-layer block ' ...
               '(%d words). Wrong num_layers, or empty capture?'], ...
               fname, numel(u), num_layers, block);
    end
    u = u(1:keep);
    U = reshape(u, block, []);

    scale = 2^14;
    N  = numel(U(1:words_per_layer, :)) / 2;   % samples per channel
    iq = complex(zeros(num_layers, N));

    for L = 1:num_layers
        rows = (L-1)*words_per_layer + (1:words_per_layer);
        w = reshape(U(rows, :), 1, []);
        a = double(typecast(uint16(w(1:2:end)), 'int16'));   % I
        b = double(typecast(uint16(w(2:2:end)), 'int16'));   % Q

        if ny_zone == 1
            iq(L, :) = complex(a, b) / scale;
        else
            iq(L, :) = complex(b, a) / scale;
        end
    end
end
