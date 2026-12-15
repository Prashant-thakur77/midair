// Under the hood page.
import { boot } from './shell';
import { mountMotif } from './motif';
import { mountGate, mountHoodTables } from './hood-kit';

mountGate();
mountHoodTables();
boot();
mountMotif();
