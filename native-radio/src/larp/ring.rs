//! Producer-side mixer ring accounting. The game reads complete 1024-byte
//! blocks (256 stereo frames). The underlying ring itself is 96000 bytes, so
//! a block can straddle the end; request contiguous PCM once, then split copy.
const SAMPLE: usize = 2;
const FRAME: usize = 4;
pub const STEP: usize = 1024;
pub const FRAMES: usize = STEP / FRAME;
const CHUNK: usize = 8 * STEP;

/// The caller holds the stock ring lock while copying and committing the
/// returned offsets. Source returns only complete contiguous stereo frames,
/// zero for unavailable data. Never claim an unwritten or partial block.
pub fn fill(ring: &mut [i16], at: u32, held: u32, mut source: impl FnMut(&mut [i16]) -> usize) -> Option<[u32; 2]> {
    let size = ring.len() * SAMPLE;
    let at = at as usize;
    let held = held as usize;
    if size == 0 || size % FRAME != 0 || at >= size || at % FRAME != 0 || held > size || held % FRAME != 0 {
        return None;
    }
    let room = (size - held) / STEP * STEP;
    let mut pcm = [0i16; CHUNK / SAMPLE];
    let mut made = 0;
    while made < room {
        let request = (room - made).min(CHUNK);
        let got = source(&mut pcm[..request / SAMPLE]);
        if got == 0 || got > request / FRAME || got % FRAMES != 0 {
            break;
        }
        let bytes = got * FRAME;
        let start = (at + made) % size;
        let tail = bytes.min(size - start);
        ring[start / SAMPLE..(start + tail) / SAMPLE].copy_from_slice(&pcm[..tail / SAMPLE]);
        ring[..(bytes - tail) / SAMPLE].copy_from_slice(&pcm[tail / SAMPLE..bytes / SAMPLE]);
        made += bytes;
        if bytes < request { break; }
    }
    Some([((at + made) % size) as u32, (held + made) as u32])
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn unavailable_source_does_not_commit_startup_silence() {
        let mut ring = vec![42; 48000];
        assert_eq!(fill(&mut ring, 0, 0, |_| 0), Some([0, 0]));
        assert!(ring.iter().all(|&n| n == 42));
    }
    #[test]
    fn valid_contiguous_blocks_wrap_without_advancing_past_short_source() {
        let mut ring = vec![0; 48000];
        let mut calls = 0;
        let result = fill(&mut ring, 95744, 0, |out| {
            calls += 1;
            for (i, sample) in out[..512].iter_mut().enumerate() { *sample = i as i16 + 1; }
            256
        });
        assert_eq!(calls, 1, "do not issue a second source read after a short contiguous block");
        assert_eq!(result, Some([768, 1024]));
        assert_eq!(&ring[47872..], &(1..=128).collect::<Vec<i16>>());
        assert_eq!(&ring[..384], &(129..=512).collect::<Vec<i16>>());
        assert!(ring[384..47872].iter().all(|&n| n == 0));
    }
    #[test]
    fn preserves_held_bytes_and_refuses_partial_mixer_block() {
        let mut ring = vec![99; 48000];
        assert_eq!(fill(&mut ring, 1024, 94976, |out| { out.fill(7); 255 }), Some([1024, 94976]));
        assert!(ring.iter().all(|&n| n == 99));
        assert_eq!(fill(&mut ring, 1024, 94976, |out| {out.fill(7); 256}), Some([2048, 96000]));
        assert_eq!(ring[512..1024], [7;512]);
    }
    #[test]
    fn full_producer_uses_only_complete_blocks_and_leaves_partial_tail_unclaimed() {
        let mut ring = vec![0;48000];
        let mut frames=0;
        let result = fill(&mut ring,0,0,|out| {
            let n=out.len()/2;
            frames+=n;
            out.fill(12);
            n
        });
        assert_eq!(result,Some([95232,95232]));
        assert_eq!(frames,23808);
        assert!(ring[..47616].iter().all(|&v|v==12));
        assert!(ring[47616..].iter().all(|&v|v==0));
    }
}
