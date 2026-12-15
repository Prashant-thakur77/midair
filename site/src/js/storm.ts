// Storm-maker page.
import { boot } from './shell';
import { mountMotif } from './motif';
import { mountLoop, mountCaseList, mountStormTables } from './storm-kit';

mountLoop();
mountCaseList();
mountStormTables();
boot();
mountMotif();
