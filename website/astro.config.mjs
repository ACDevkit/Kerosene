import { defineConfig } from 'astro/config';

export default defineConfig({
  site: 'https://kerosene.example.com',
  trailingSlash: 'ignore',
  build: { format: 'directory' },
  devToolbar: { enabled: false },
});
