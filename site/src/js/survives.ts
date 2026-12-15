// Crash test page.
import { boot } from './shell';
import { mountMotif } from './motif';
import { mountFaults, mountTag } from './survives-kit';

boot();
mountFaults();
mountTag();
mountMotif();
