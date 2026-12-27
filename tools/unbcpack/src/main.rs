//! unbcpack <tables> <file> <BC format>: each line of input is
//! "offset packed unpacked name"; writes the unpacked blocks to that name.
use std::io::{BufRead, Read, Seek, SeekFrom};

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let args: Vec<String> = std::env::args().collect();
    if args.len() != 4 {
        return Err("unbcpack <tables> <file> <BC format>".into());
    }
    let tables = fast_bcpack::Tables::parse(&std::fs::read(&args[1])?).map_err(|e| format!("tables: {e:?}"))?;
    let mut file = std::fs::File::open(&args[2])?;
    let format: u8 = args[3].parse()?;
    for line in std::io::stdin().lock().lines() {
        let line = line?;
        let mut words = line.splitn(4, ' ');
        let mut next = || words.next().ok_or("a line needs offset, packed, unpacked and a name");
        let (offset, packed, unpacked, name): (u64, u64, usize, &str) = (next()?.parse()?, next()?.parse()?, next()?.parse()?, next()?);
        if packed > 1 << 24 || unpacked > 1 << 24 {
            return Err("too large".into());
        }
        file.seek(SeekFrom::Start(offset))?;
        let mut from = Vec::new();
        file.by_ref().take(packed).read_to_end(&mut from)?;
        let mut to = vec![0u8; unpacked];
        fast_bcpack::decode(format, &from, &mut to, &tables).map_err(|e| format!("{name}: {e:?}"))?;
        std::fs::write(name, &to)?;
    }
    Ok(())
}
